/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC Radiance Cache's update path (after rt_path.hlsli, with SHARC_UPDATE=1; rt_sharc.hlsli: compiled with NVIDIA's SHaRC
// 1.8.3 headers, not part of this file), RTX Remix's form [NV: dxvk-remix a437ee8c src\dxvk\shaders\rtx: RXu =
// pass\sharc\sharc_integrator_utilities.slangh, RXi = algorithm\integrator_indirect.slangh, RXg =
// pass\sharc\sharc_update_grid.slangh]. rt_sharc_bits.h has the other programs' forms.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_UPDATE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_UPDATE_HLSLI_

#if defined(GI_RTXDI) && !SHARC_QUERY
#error The cache's update is no ReSTIR GI pass: its paths have no roulette and no reservoir
#endif
#if defined(PATH_REORDER) && SHARC_ENABLE_RESPONSIVE_LIGHTING
#error SharcGetResponsiveIndexOffset reads a key back that this path wrote before the sort: mark the keys reordercoherent first (hlsl-specs 0027)
#endif
#if defined(UNIFIED_PT) || defined(HIT_SHINE)
#error The light cache holds matte light alone: an update that shines needs NVIDIA's least roughness of 0.4 first [NV: SHARC AGENTS.md:313, :455-459]
#endif

#if defined(SHARC_ROOM)
#include SHARC_ROOM  // tests only (test/tw_sharc_update): a room of known own light, colour and sky, by formula
#endif

// A hit answers by its material's slot (rt_material_slot.hlsli); the tests' room by its own colour, but where it brings materials too.
#if defined(RT_HIT_MATERIALS) && (!defined(SHARC_ROOM) || defined(HIT_MATERIAL_ROOM))
#define SLOT_UPDATE
#endif

// Hits after the start, the last one stored too [NV: RXi:954, :967]: 4 with a path a 4 x 4 block, 2 at a number of records a frame, as her
// levels' light bounces are [NV: path_state.slangh:251-263, rtx_options.cpp:433, :491, :513]; at depth 3 4 there too (rt_d3d12.hpp).
static const uint SHARC_BOUNCES = (sharc_grid >> 26u) & 7u;

// This frame's records, for the host's SharcTarget (rt_sharc_host.hpp): counted where sharc_grid's last bit asks.
RWStructuredBuffer<uint> sharc_records : register(u186);

// The render pixel whose path updates the cache from block `cell` this frame: Remix's lattice, one jitter a frame for every
// block, the host's [NV: RXg:33-38]; SHARC_RANDOM_PIXEL: a random one of each block.
uint2 SharcUpdatePixel(uint2 cell) {
  const float2 block = float2(width, height) / float2(sharc_grid & 0x1FFFu, (sharc_grid >> 13u) & 0x1FFFu);
  if ((sharc_flags & SHARC_RANDOM_PIXEL) != 0u) {
    const float2 random = float2(Random(uint4(cell, frame, DIM_SHARC_PICK)), Random(uint4(cell, frame, DIM_SHARC_PICK + 1u)));
    return uint2((float2(cell) + random) * block);
  }
  return uint2((float2(cell) + sharc_jitter) * block);
}

// Light handed back to the surface met before (none: as it is): at most sharc_too_bright means of its voxel (0, or a voxel
// without light yet: no limit) [NV: RXu:94-121].
float3 SharcLimited(SharcState state, float3 light) {
#if SHARC_UPDATE
  if (sharc_too_bright <= 0.f || state.pathLength == 0u) return light;
  const SharcVoxelData voxel = SharcGetVoxelData(sharc_resolved, state.cacheIndices[0]);
  const float mean = SharcRadianceLuma(voxel.accumulatedRadiance);
  if (voxel.accumulatedSampleNum <= SHARC_SAMPLE_NUM_THRESHOLD || mean <= 1e-6f) return light;
  const float handed = SharcLuma(light * state.sampleWeights[0]);
  const float most = mean * sharc_too_bright;
#if defined(CONTROL_SHARC_COUNTS)
  InterlockedAdd(sharc_keys[SHARC_COUNTS], uint64_t(1));
  if (handed > most) InterlockedAdd(sharc_keys[SHARC_COUNTS + 1u], uint64_t(1));
#endif
  return (handed > most) ? light * (most / handed) : light;
#else
  return light;
#endif
}

// One path from the surface `camera` sees through render pixel `pixel` of the view `registers`, its random numbers `seed`'s
// (x, y, frame). Every hit is stored under its triangle's normal, as the reader asks. Its own light (the sun's and one
// torch's) goes to the surfaces before it alone, the start's is not made: a reader makes a hit's own light fresh [NV:
// RXu:300-311]. (A glow of the hit belongs to `own` too: a reader passes emissive 0.) SHaRC ends the path where a voxel
// answers or none is free, and spreads the light over frames. No roulette [NV:
// rtx_spatially_hashed_radiance_cache.cpp:181-182], no read of the cache by the reader's rules, no light from the screen.
// The light that arrives at the start is returned; without `writes` no buffer is touched and the path runs to its last hit.
// `cell`: its block, whose number says what of a fading thing the rays after the first one meet [NV: integrate_indirect.slangh:172-180 with
// noise.slangh:210-215]. With the first ray's number a surface seen past a fading thing would never lie in that thing's shade.
float3 CacheUpdatePath(uint2 pixel, uint2 cell, uint3 seed, float4 registers[4], float3 camera, bool writes) {
  const float3 shade = KeptShade();
  const bool whole = (sharc_flags & SHARC_WHOLE_LIGHT) != 0u;
  const SharcParameters sharc = Sharc();
  SharcState state;
  SharcInit(state);
  // The points of a pixel's ray keep clip.xy = ndc x clip.w.
  const float2 ndc = ((float2(pixel) + 0.5f) / float2(width, height) * 2.f - 1.f) * float2(1.f, -1.f);
  const float3 along = cross(registers[0].xyz - ndc.x * registers[3].xyz, registers[1].xyz - ndc.y * registers[3].xyz);
  float3 direction = normalize((dot(along, registers[3].xyz) < 0.f) ? -along : along);
  float3 origin = camera;
  start_card = NO_CARD;
  float3 leaving_normal = 0.f;
  float3 throughput = 1.f;
  float3 arriving = 0.f;
  // The path tracer's cone, from the camera on, its pixel and a throughput of 1 [NV: RTXPT Rtxpt\Sharc\SharcIntegration.cpp:347-359 the
  // training runs the same path tracer; PathTracerSHaRC.hlsli:159-168]. These paths never vote (rt_neeat.hlsli, Build).
#if defined(PATH_FIREFLY) || defined(RT_HIT_MATERIALS)
  PathCone cone = CameraCone();
#endif
#if defined(PATH_FIREFLY)
  path_place.pixel = pixel;
#endif
  [loop]
  for (uint vertex = 0u; vertex <= SHARC_BOUNCES + 1u; ++vertex) {
    SER_BEGIN
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.f;
    ray.TMax = SHARC_RAY_LENGTH;
#if defined(RT_HIT_MATERIALS)
    // Water by the paths' own form: a cell under it has the light that comes to it there [NV: dxvk-remix a437ee8 integrator_indirect.slangh, one integrator
    // for the paths and the cache]. The camera's ray goes to the bed that the picture shows. What the crossings leave goes into both carriers, below.
    float3 radiance = 0.f;
    const float3 before = throughput;
    throughput = 1.f;
    WaterMet met_water = (WaterMet)0;
    const uint asks = WaterIsSurface(false, (lights_in_bounce & LIGHTS_WATER_BENT) != 0u && vertex != 0u, false) ? (PATH_RAYS_UNTIL_ROUND_2 | WATER_AT_HITS) : PATH_RAYS_UNTIL_ROUND_2;
    TRACE_SURFACE_OF(query, ray, asks)
    [loop]
    for (uint sheet = 0u; sheet < WATER_SHEETS && asks != PATH_RAYS_UNTIL_ROUND_2 && query.CommittedStatus() != COMMITTED_NOTHING
                          && RecordIsWater(query.CommittedInstanceID() + query.CommittedGeometryIndex()); ++sheet) {
      const uint sheet_record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
      ConeReaches(query.CommittedRayT(), cone);
      CrossSheet(met_water, sheet_record, HitSurfacePoint(sheet_record, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), direction, HIT_CARD(query)),
                 query.CommittedRayT(), true, false, Random(uint4(seed, DIM_SHARC_THROUGH + vertex * 2u + 1u)), origin, direction, radiance, throughput);
      ray.Origin = origin;
      ray.Direction = direction;
      TRACE_SURFACE_AGAIN(query, ray, asks)
    }
    const float3 crossings_left = throughput;
    throughput = before * crossings_left;
    if (met_water.behind) {
      const float3 haze = SharcInput(radiance);
      arriving += before * haze;
      if (writes) {
        if ((path_flags & PATH_REFLECT_FOG) != 0u) SharcUpdateMiss(sharc, state, haze);
        SharcSetThroughput(state, crossings_left);
      }
    }
#else
    TRACE_SURFACE(query, ray)
#endif
    fade_pixel = cell;
    if (query.CommittedStatus() == COMMITTED_NOTHING) {
      SER_CHECK(0u)
      if (vertex != 0u) {
#if defined(SHARC_ROOM)
        float3 sky = SharcInput(RoomSky());
#else
        // The map's MIP 0 at every vertex [NV: dxvk-remix integrator_indirect.slangh:386, whose update this is; RTXPT
        // Rtxpt\Shaders\IntroSample\SHaRCUpdate.hlsl:144].
        float3 sky = SharcInput(SkyLight(direction, shade, 0.f) * SkyCalibration(leaving_normal));
#endif
        sky *= PART_WATER_LEFT(met_water, false, origin, direction, ray.TMax);
#if defined(PATH_FIREFLY)
        sky *= FireflyShare(sky, cone.firefly_k);  // as in the paths (rt_path.hlsli EscapedSky), at the training paths' threshold
#endif
        arriving += throughput * sky;
        if (writes) {
          SharcUpdateMiss(sharc, state, SharcLimited(state, sky));
        }
      }
      break;
    }
    if (vertex > SHARC_BOUNCES) {
      SER_CHECK(0u)
      break;
    }
    // Not the camera's own hit [NV: RTXPT PathTracerHandleHit.hlsli:165-166]; every hit from here on is lit and stored: no end to tell.
    if (vertex != 0u) {
      PATH_SORT_BY_HIT
    }
    const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
    const SurfacePoint surface_point = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(),
                                                       query.CommittedObjectToWorld3x4(), direction, HIT_CARD(query));
    start_card = HIT_CARD(query);
    const float3 position = surface_point.position;
    const float3 normal = surface_point.face_normal;
#if defined(PATH_FIREFLY) || defined(RT_HIT_MATERIALS)
    ConeReaches(query.CommittedRayT(), cone);
#endif
#if defined(PATH_FIREFLY)
    path_place.cone = cone;
#endif
#if !defined(SLOT_UPDATE)
    const float transmittance = SurfaceTransmittance(COMMITTED_FLAGS(query));
#endif
#if defined(SHARC_ROOM) && !defined(SLOT_UPDATE)
    const float3 colour = RoomColour(position);
#else
#if defined(RT_HIT_MATERIALS)
    const HitMaterial material = READ_HIT_MATERIAL(query, surface_point, direction, cone);
    const MaterialSlot slot = SlotOf(material, COMMITTED_FLAGS(query), -direction);
    const float3 colour = material.surface.base_colour;
    const bool renews = writes && material.from_cell;
#else
    const float3 colour = HitColour(position, normal);
    const bool renews = writes;
#endif
    // A cell the rays still ask for stays (rt_path.hlsli CACHE_ROOM) [NV: Binder, Fricke, Keller 2019 3.4.3: evicted is what was
    // not queried for a time; SHaRC renews a voxel in the same place, by an update path's hit, SharcCommon.h SharcUpdateHit].
    // Every lane writes the same words. With the hits' own materials: by the hits alone that asked their cell.
    uint asked;
    if (renews && CacheFind(position, normal, asked) && cache_albedo[asked].x != 0u) {
      cache_albedo[asked] = uint2(cache_albedo[asked].x, frame + 1u);
#if !defined(CONTROL_CACHE_FIRST_EMPTY)
    } else if (renews) {
      // The camera's distance gave this place another cell size: the new cell takes the mean of the smaller cells' colours, else
      // the larger one's [NV: Binder, Fricke, Keller 2019 3.4.2, copied to the other resolution; the place and the one step up or
      // down: SHaRC SHARC_BLEND_ADJACENT_LEVELS, SharcCommon.h:947-972, a voxel that an update path's hit made]. Not only in
      // the frame the camera moves, as SHaRC: it makes its light again by rays, this colour comes from the picture alone.
      // [OURS OP-416: the smaller cells before the larger one, where both are there.]
      // Alpha 0: no look-up of this frame takes it, whichever lane came first; the next resolve makes it 255. Every lane writes
      // the same words.
      const float size = CacheCellSize(position);
      const uint face = CacheFace(normal);
      const int3 place = int3(floor(GlobalPlace(position) / size));
      float4 carried = 0.f;
      [loop]
      for (uint other = (size > CACHE_CELL) ? 0u : 8u; other < 9u && (other < 8u || carried.w == 0.f); ++other) {
        const bool smaller = other < 8u;
        const int3 there = smaller ? (place * 2 + int3(other & 1u, (other >> 1u) & 1u, other >> 2u)) : (place >> 1);
        uint slot, key, from;
        CacheCellAt(there, smaller ? (size * 0.5f) : (size * 2.f), face, slot, key);
        if (!CacheFindKey(slot, key, from)) continue;
        const uint packed = cache_albedo[from].x;
        if ((packed >> 24) != 0u) carried += float4(packed & 0xFFu, (packed >> 8) & 0xFFu, (packed >> 16) & 0xFFu, 1.f);
      }
      if (carried.w > 0.f && CacheClaim(position, normal, asked)) {
        const uint3 bytes = (uint3)(carried.rgb / carried.w + 0.5f);
        cache_albedo[asked] = uint2(max(bytes.r | (bytes.g << 8) | (bytes.b << 16), 1u), frame + 1u);
      }
#endif
    }
#endif
    // The haze on this part: its own light to every surface before it, then its dimming, then the hit's light, RTX Remix's order [NV:
    // RXu:206-213]. A cell's light is clear up to its reader: that part is the reader's. Not through SharcUpdateHit's own light, whose
    // weight has the dimming in it already; no SharcLimited (Remix has none on it).
    if (vertex != 0u) {
      const FogOnWay fog = FogBetween(origin, position, false);
      // The water on it too, as in the paths (rt_path.hlsli); never on the camera's own part.
      const float3 water_left = PART_WATER_LEFT(met_water, false, origin, direction, query.CommittedRayT());
      const float3 haze = SharcInput(fog.light) * ((direction.y > 0.f) ? water_left : 1.f);
      arriving += throughput * haze;
      throughput *= fog.left * water_left;
      if (writes && (path_flags & PATH_REFLECT_FOG) != 0u) {
        SharcUpdateMiss(sharc, state, haze);  // adds light, counts no sample
        SharcSetThroughput(state, fog.left);
      }
#if defined(RT_HIT_MATERIALS)
      if (writes) SharcSetThroughput(state, water_left);
#endif
    }
    float3 own = 0.f;
    if (vertex != 0u || whole) {
#if defined(SHARC_ROOM)
      own = SharcInput(RoomLight(position));
#elif defined(SLOT_UPDATE)
      own = SharcInput(UnseenLight(LeavingOrigin(position, normal, surface_point.error_scale), LeavingOrigin(position, -normal, surface_point.error_scale), slot, -direction,
                                   uint4(seed, DIM_SHARC_LIGHTS + vertex * 2u)));
#else
      own = SharcInput(UnseenLight(LeavingOrigin(position, normal, surface_point.error_scale), LeavingOrigin(position, -normal, surface_point.error_scale), SHADING_NORMAL(normal),
                                   colour, transmittance, uint4(seed, DIM_SHARC_LIGHTS + vertex * 2u)));
#endif
    }
    if (vertex != 0u) arriving += throughput * own;
    if (writes) {
      const float3 handed = SharcLimited(state, own);
      const SharcHitData hit = MakeSharcHit(position, normal, records[record_index].z >> 16, whole ? 0.f : handed, SharcDemodulation(colour));
      if ((sharc_grid >> 31u) != 0u) {
        // Every surface before it is added, one atomic a wave [NV: RXu:143-159, :307-311].
        const uint adding = WaveActiveCountBits(true);
        if (WaveIsFirstLane()) InterlockedAdd(sharc_records[0], adding);
      }
      if (!SharcUpdateHit(sharc, state, hit, whole ? handed : 0.f, Random(uint4(seed, DIM_SHARC_HIT + vertex * 2u)))) break;
#if !defined(SLOT_UPDATE) || defined(MUTANT_SLOT_UPDATE_EARLY)
      SharcSetThroughput(state, colour);
#endif
    }
    if (vertex == SHARC_BOUNCES && (sharc_flags & SHARC_LAST_RAY) == 0u) break;
#if defined(SLOT_UPDATE)
    // The cells before the next hit get its light as this one's draw sends it on: the draw first, then its weight for the cache [NV: RTXPT
    // IntroSample\SHaRCUpdate.hlsl:119-124, :170-172]. By the base colour every cell in front of a leaf would be wrong.
    float3 next_direction;
    float next_density;
    float side_share;
    bool mirrored;
    const float3 kept = SlotDraw(slot, -direction, float3(Random(uint4(seed, DIM_SHARC_THROUGH + vertex * 2u)), Random(uint4(seed, DIM_SHARC_DIRECTION + vertex * 2u)),
                                                          Random(uint4(seed, DIM_SHARC_DIRECTION + vertex * 2u + 1u))),
                                 next_direction, next_density, side_share, mirrored);
    if (!any(kept > 0.f)) break;
#if !defined(MUTANT_SLOT_UPDATE_EARLY)
    if (writes) {
      SharcSetThroughput(state, kept);
    }
#endif
    throughput *= kept;
    const bool to_back = dot(next_direction, slot.normal) < 0.f;
    leaving_normal = to_back ? -slot.normal : slot.normal;
    origin = LeavingOrigin(position, SlotBehind(slot.kind, slot.normal, slot.face, next_direction) ? -normal : normal, surface_point.error_scale);
    direction = next_direction;
    cone = ScatteredCone(cone, next_density, 1.f, side_share);
#else
    throughput *= colour;
    // [OURS until R-2386: a leaf or cloth passes a fixed share of the paths to its far side (SurfaceTransmittance), as the paths
    // that read the cache do. Remix asks the hit's material, which the ray scene's records do not hold.]
    const bool through = transmittance > 0.f && Random(uint4(seed, DIM_SHARC_THROUGH + vertex * 2u)) < transmittance;
    leaving_normal = through ? -SHADING_NORMAL(normal) : SHADING_NORMAL(normal);
    origin = LeavingOrigin(position, through ? -normal : normal, surface_point.error_scale);
    direction = CosineDirection(leaving_normal, Random(uint4(seed, DIM_SHARC_DIRECTION + vertex * 2u)),
                                Random(uint4(seed, DIM_SHARC_DIRECTION + vertex * 2u + 1u)));
#if defined(PATH_FIREFLY) || defined(RT_HIT_MATERIALS)
    const float scatter_share = through ? transmittance : (1.f - transmittance);
    cone = ScatteredCone(cone, max(dot(leaving_normal, direction), 0.f) / 3.14159265f * scatter_share, 1.f, scatter_share);
#endif
#endif
    SER_CHECK((vertex != 0u) ? 1u : 0u)
  }
#if defined(PATH_REORDER) && defined(CONTROL_SER_TOLD)
  if (ser_wrong && writes) SharcUpdateMiss(sharc, state, SharcLimited(state, 1.f));
#endif
  return arriving;
}

#if SHARC_QUERY
// RTX Remix's one dispatch (SharcUpdateRows) [NV: integrate_indirect.slangh:83-119, RXg:117-135]: true: `id` was a thread of the update's rows,
// its path is done; else `id` is now the paths' texel. The paths read the cells the last frame's resolve left; this frame's comes behind them.
bool SharcOnePassThread(inout uint2 id) {
  const uint2 blocks = uint2(sharc_grid & 0x1FFFu, (sharc_grid >> 13u) & 0x1FFFu);
  const uint row_width = (bounce_field != 0u) ? (bounce_width + 1u) / 2u : bounce_width;  // the paths' dispatch (rt_checkerboard.hlsli)
  const uint rows = SharcUpdateRows(blocks.x * blocks.y, row_width);
  if (id.y >= rows) {
    id.y -= rows;
    return false;
  }
  const uint index = id.y * row_width + id.x;
  // [OURS: the test of id.x. A thread past the row's end, in the last group across, has the number of the next row's first ones: their paths
  // would be traced and counted twice. RTX Remix's ray generation shader, her default, has no such thread.]
  if (id.x < row_width && index < blocks.x * blocks.y) {
    cache_path = true;
    // rt_sharc_update.hlsl's main, line by line: called from there too, as one function, dxc writes the update's own kernels in another order.
    const uint2 cell = uint2(index % blocks.x, index / blocks.x);
    const uint2 pixel = SharcUpdatePixel(cell);
    fade_pixel = pixel;
    if (any(pixel >= uint2(width, height)) || light_kept[1].w <= 0.f) return true;
    CacheUpdatePath(pixel, cell, uint3(pixel, frame), view_projection, Camera(), true);
  }
  return true;
}
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_UPDATE_HLSLI_
