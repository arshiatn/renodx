// The ReSTIR PT module's passes over a small picture (picture.hpp), one unit a build: its G-buffer from camera rays, live
// reservoirs planted where the final pass reads, what the passes stored, a frame's surfaces, and reconnection rays to the far
// wall and between planes with far corners.
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"

RWTexture2D<float4> picture_positions : register(u200);
RWTexture2D<float4> picture_normals : register(u201);
RWTexture2D<float4> picture_albedo : register(u202);
RWTexture2D<unorm float> picture_roughness : register(u203);
RWStructuredBuffer<float4> picture_rows : register(u204);
RWTexture2D<unorm float4> picture_f0 : register(u205);

// The normals a leaf may hold (plants.hpp), `face` its card's: 0 the one of its side seen from behind; on a standing card 1 upright, as the
// game's grass and most of its leaves, 2 the same 20 degrees further, past the card.
float3 LeafNormal(uint kind, float3 normal, float3 face) {
  if (kind == 0u) return -normal;
  if (abs(face.y) > 0.01f) return normal;
  return (kind == 1u) ? float3(0.f, 1.f, 0.f) : float3(0.f, 0.9396926f, 0.f) - 0.3420201f * face;
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(width, height))) return;
  const uint first = pixel.y * width + pixel.x;
#if defined(PICTURE_GBUFFER)
  const float2 clip = ((float2(pixel) + 0.5f - jitter_words.xy) / float2(width, height) * 2.f - 1.f) * float2(1.f, -1.f);
  const float3 right = view_projection[0].xyz;
  const float3 up = view_projection[1].xyz;
  RayDesc ray;
  ray.Origin = Camera();
  ray.Direction = normalize(view_projection[3].xyz + right * (clip.x / dot(right, right)) + up * (clip.y / dot(up, up)));
  ray.TMin = 0.f;
  ray.TMax = 1.0e4f;
  fade_number = 1.f;  // past all that fades, whatever its share: a view's first surfaces stay the same
  TRACE_SURFACE(query, ray)
  picture_rows[first] = -1.f;
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) {
    picture_positions[pixel] = 0.f;
    picture_normals[pixel] = 0.f;
    picture_albedo[pixel] = 0.f;
    picture_roughness[pixel] = 0.f;
    picture_f0[pixel] = 0.f;
    return;
  }
  const uint record_index = query.CommittedInstanceID() + query.CommittedGeometryIndex();
  const SurfacePoint surface_point = HitSurfacePoint(record_index, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(),
                                                     query.CommittedObjectToWorld3x4(), ray.Direction);
  const float3 position = surface_point.position;
  picture_positions[pixel] = float4(position, distance(position, Camera()));
  picture_rows[first] = float(query.CommittedInstanceIndex());
  const float3 place = mul(query.CommittedWorldToObject3x4(), float4(position, 1.f));  // on its object
#if defined(PICTURE_FLAT)
  picture_normals[pixel] = float4(surface_point.face_normal, 0.f);
#else
  // Tilted like a normal map's, up to ~17 degrees.
#if defined(PICTURE_OBJECT_NORMALS)
  const float3 bumps = mul((float3x3)query.CommittedObjectToWorld3x4(), sin(place.yzx * float3(7.f, 5.f, 3.f) + place.zxy));  // they move and turn with their object
#else
  const float3 bumps = sin(position.yzx * float3(7.f, 5.f, 3.f) + position.zxy);
#endif
  picture_normals[pixel] = float4(normalize(surface_point.face_normal + 0.2f * bumps), 0.f);
#endif
#if defined(PICTURE_ONE_NORMAL)
  picture_normals[pixel] = float4(normalize(PICTURE_ONE_NORMAL), 0.f);  // every surface's, whatever its triangle's
#endif
  // A colour a 2 m tile of the object, one tile in 16 without any, one in 16 darker than PtBaseColour's least.
  const uint3 tile = uint3(int3(floor(place * 0.5f + 0.01f)) + 1024);
#if !defined(PICTURE_ONE_MATERIAL)
  const uint number = (tile.x * 73u ^ tile.y * 151u ^ tile.z * 283u) & 15u;
#else
  const uint number = 13u;
#endif
  const float3 colour = (number == 0u) ? 0.f : (number == 1u) ? 3.f / 255.f : float3((uint3(number, number * 7u, number * 13u) & 15u) * 16u + 15u) / 255.f;
  picture_albedo[pixel] = float4(colour, 1.f);
#if defined(PICTURE_STRAND)
  if ((number & 1u) <= PICTURE_STRAND) picture_normals[pixel] = float4(picture_normals[pixel].xyz, 2.f);  // plants and cloth: 0 every other tile, 1 all
#if defined(PICTURE_LEAF)
  if ((number & 1u) <= PICTURE_STRAND) picture_normals[pixel] = float4(LeafNormal(PICTURE_LEAF, picture_normals[pixel].xyz, surface_point.face_normal), 2.f);
#endif
#endif
#if defined(PICTURE_ONE_COLOUR)
  picture_albedo[pixel] = 0.5f;  // with one roughness: NVIDIA's material test keeps no two pixels apart
#endif
#if defined(PICTURE_DARK_GROUND)
  if (position.y < 0.001f) picture_albedo[pixel] = float4((1.f / 255.f).xxx, 1.f);
#endif
  picture_roughness[pixel] = float(number * 16u + 15u) / 255.f;
#if defined(PICTURE_ONE_COLOUR)
  picture_roughness[pixel] = 0.5f;
#endif
#if defined(PICTURE_F0)
  picture_f0[pixel] = PICTURE_F0;
#else
  picture_f0[pixel] = 0.f;
#endif
#if defined(PICTURE_SHINE)
  // The shine's tiles (shine.hpp): ten on the ground, five along x, two along z; the rest of the scene matte. In the first row F0 0.04
  // on a base colour of 0.5, the last tile a dark one; in the second F0 1 without a base colour, the last tile's normal turned by 30
  // degrees. Beside the second row two more, white ones: polished plastic on its left, a rough half metal on its right.
  picture_albedo[pixel] = float4((128.f / 255.f).xxx, 1.f);
  picture_roughness[pixel] = 0.5f;
  const float3 on_map = GlobalPlace(position);
  const int column = int(floor((on_map.x + 3.25f) / 1.3f));
  if (surface_point.face_normal.y > 0.99f && abs(on_map.y) < 0.001f && column >= ((on_map.z >= 2.f) ? -1 : 0) && column < ((on_map.z >= 2.f) ? 6 : 5) && on_map.z >= 0.3f && on_map.z < 5.5f) {
    const bool second = on_map.z >= 2.f;
    const uint rough_codes[4] = {0u, 13u, 77u, 224u};
    const bool turned = second && column == 4;
    const bool dark = !second && column == 4;
    picture_roughness[pixel] = float(dark ? 128u : rough_codes[turned ? 2 : clamp(column, 0, 3)]) / 255.f;
    picture_albedo[pixel] = float4(((dark ? 5.f : ((second && !turned) ? 0.f : 128.f)) / 255.f).xxx, 1.f);
    picture_f0[pixel] = float4(((dark ? 23.f : ((second && !turned) ? 255.f : 59.f)) / 255.f).xxx, 0.f);
    if (turned) picture_normals[pixel] = float4(0.5f, 0.8660254f, 0.f, 0.f);
    if (column < 0 || column == 5) {
      picture_roughness[pixel] = float((column < 0) ? 13u : 224u) / 255.f;
      picture_albedo[pixel] = float4((((column < 0) ? 245.f : 122.f) / 255.f).xxx, 1.f);
      picture_f0[pixel] = float4((((column < 0) ? 59.f : 189.f) / 255.f).xxx, 0.f);
    }
  }
#endif
#if defined(PICTURE_LEAVES)
  // The card's tiles (plants.hpp), all of them a leaf's: four materials along x, 1.8 m each, and LeafNormal's three upward, 1.6 m each. The
  // rest is matte.
  picture_albedo[pixel] = float4((128.f / 255.f).xxx, 1.f);
  picture_roughness[pixel] = 0.5f;
  const int2 leaf = int2(floor((position.xy - float2(-3.6f, 0.4f)) / float2(1.8f, 1.6f)));
  if (abs(position.z - 4.f) < 0.001f && all(leaf >= 0) && all(leaf < int2(4, 3))) {
    const uint leaf_codes[4][3] = {{0u, 186u, 128u}, {77u, 59u, 26u}, {102u, 35u, 26u}, {224u, 186u, 128u}};  // roughness, F0, base colour
    picture_roughness[pixel] = float(leaf_codes[leaf.x][0]) / 255.f;
    picture_f0[pixel] = float4((float(leaf_codes[leaf.x][1]) / 255.f).xxx, 0.f);
    picture_albedo[pixel] = float4((float(leaf_codes[leaf.x][2]) / 255.f).xxx, 1.f);
    picture_normals[pixel] = float4(LeafNormal(uint(leaf.y), surface_point.face_normal, surface_point.face_normal), 2.f);
  }
#endif
#if defined(PICTURE_SHEETS)
  // The card of two halves (sheets.hpp), six tiles of 0.9 m along its x: cloth that shines twice and matte cloth on its thin half, a wall of that
  // one's colour, a leaf as the game draws it (65 % upright) and a branch on the solid one. PICTURE_SHEETS 0: no cloth is marked as a sheet.
  picture_albedo[pixel] = float4((128.f / 255.f).xxx, 1.f);
  picture_roughness[pixel] = 0.5f;
  const int column = int(floor((place.x + 2.7f) / 0.9f));
  const float3 on_map = GlobalPlace(position);
  if ((abs(on_map.y - 3.f) < 0.001f || abs(on_map.z - 4.f) < 0.001f) && column >= 0 && column < 6) {
    if (column < 2) {
      const uint cloth_codes[2][3] = {{77u, 59u, 128u}, {224u, 186u, 26u}};  // roughness, F0, base colour
      picture_roughness[pixel] = float(cloth_codes[column][0]) / 255.f;
      picture_f0[pixel] = float4((float(cloth_codes[column][1]) / 255.f).xxx, 0.f);
      picture_albedo[pixel] = float4((float(cloth_codes[column][2]) / 255.f).xxx, 1.f);
    }
#if defined(PICTURE_BRANCH_MARKED)
    const bool marked = column == 5;  // tests only
#else
    const bool marked = PICTURE_SHEETS != 0 && column < 3;
#endif
    const float3 face = surface_point.face_normal;
    picture_normals[pixel] = float4((column == 4) ? normalize(0.35f * face + float3(0.f, 0.65f, 0.f)) : face, ((column == 3) ? 0.f : 2.f) + (marked ? GUIDE_SHEET : 0.f));
  }
#endif
#if defined(PICTURE_WATER)
  // The water's strip on the ground (water.hpp), F0 0.02 and 0.15, over a smooth stone (2) or a black one (1); or in its place polished
  // metal (0). Behind it shiny land, the rest matte.
  picture_albedo[pixel] = float4((128.f / 255.f).xxx, 1.f);
  picture_roughness[pixel] = 0.5f;
  if (surface_point.face_normal.y > 0.99f && abs(position.y) < 0.001f) {
    if (abs(position.x) < 3.25f && position.z >= 0.3f && position.z < 5.5f) {
      if (PICTURE_WATER != 2) picture_albedo[pixel] = float4(0.f, 0.f, 0.f, 1.f);
      picture_roughness[pixel] = 0.f;
      picture_f0[pixel] = (PICTURE_WATER == 0) ? float4(1.f, 1.f, 1.f, 0.f) : float4((((position.x < 0.f) ? 43.f : 108.f) / 255.f).xxx, 1.f);
    } else if (position.z >= 5.5f) {
      picture_f0[pixel] = float4((59.f / 255.f).xxx, 0.f);
    }
  }
#endif
#if defined(PICTURE_EVEN_HITS)
  // A path's hit past the screen's edge has the base colour of the edge's pixel (HitAlbedo), which changes with the camera:
  // every edge pixel the mean, the one of the hits on the screen.
  if (any(pixel == 0u) || any(pixel + 1u == uint2(width, height))) picture_albedo[pixel] = float4(light_kept[3].rgb, 1.f);
#endif
#elif defined(PICTURE_PLANT)
  RTXDI_PTReservoir reservoir = RTXDI_EmptyPTReservoir();
  reservoir.weightSum = 1.f;
  reservoir.targetFunction = 1.f;
  reservoir.M = 1.f;
  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.finalShadingInputBufferIndex);
  picture_rows[first] = 0.f;
#elif defined(PICTURE_STORED)
  const RTXDI_PTReservoir kept =
      RTXDI_LoadPTReservoir(g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerPreservedBufferIndex);
  picture_rows[first] = float4(kept.weightSum * kept.targetFunction,
                               RTXDI_LoadPTReservoir(g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.finalShadingInputBufferIndex).weightSum);
#elif defined(PICTURE_RANDOM)
  // The passes' own random numbers: the spatial pass's first, the final pass's first, the neighbour choice's first two.
  RTXDI_RandomSamplerState spatial = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_SPATIAL_RESAMPLING_RANDOM_SEED);
  RTXDI_RandomSamplerState shading = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_FINAL_SHADING_RANDOM_SEED);
  RTXDI_RandomSamplerState choice = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, RTXDI_PT_SPATIAL_NEIGHBOR_SELECTION_RANDOM_SEED);
  picture_rows[first].x = RTXDI_GetNextRandom(spatial);
  picture_rows[first].y = RTXDI_GetNextRandom(shading);
  picture_rows[first].z = RTXDI_GetNextRandom(choice);
  picture_rows[first].w = RTXDI_GetNextRandom(choice);
#elif defined(PICTURE_PLATE)
  // A surface near the origin and a vertex on the wall 200 m away: at odd pixels with the plate 5 cm before it.
  const float2 at = (float2(pixel) + 0.5f) / float2(width, height);
  RAB_Surface surface = RAB_EmptySurface();
  surface.position = float3(at.x * 2.f - 1.f, 1.f + 2.f * at.y, -9.f);
  surface.normal = float3(0.f, 0.f, -1.f);
  surface.origin = LeavingOrigin(surface.position, surface.normal, 9.f);
  surface.behind = LeavingOrigin(surface.position, -surface.normal, 9.f);
  const bool plate = (pixel.x & 1u) != 0u;
  const float3 vertex = float3((0.5f + 3.f * at.x) * (plate ? -1.f : 1.f), 1.f + 6.f * at.y, -209.f);
  picture_rows[first] = float4(PtVertexVisible(surface, vertex, 0.f) ? 1.f : 0.f, plate ? 1.f : 0.f, 0.f, 0.f);
#elif defined(PICTURE_FURNACE)
  // Between two planes whose corners lie 3 km away: cosine-drawn rays from surfaces near the origin, each surface then
  // joined to the point its ray met, as a reconnection joins them. x the rays that met one, y those joined, z the others
  // under ~6 degrees off the plane, w the rays that met the plane they left.
#if defined(PICTURE_TILTED)
  const float3 across = float3(0.36f, 0.8f, 0.48f);  // picture.hpp FAR_ACROSS
#else
  const float3 across = float3(0.f, 1.f, 0.f);
#endif
  const float3 along = normalize(cross(across, float3(0.f, 0.f, 1.f)));
  RTXDI_RandomSamplerState random = RTXDI_InitRandomSampler(pixel, 1u, 7u);
  uint4 count = 0u;
  [loop]
  for (uint sample_number = 0u; sample_number < 64u; ++sample_number) {
    RayDesc ray;
    ray.Origin = across * 1.5f + along * (RTXDI_GetNextRandom(random) * 200.f - 100.f);
    ray.Origin += cross(along, across) * (RTXDI_GetNextRandom(random) * 200.f - 100.f);
    ray.Direction = (RTXDI_GetNextRandom(random) < 0.5f) ? -across : across;
    ray.TMin = 0.f;
    ray.TMax = RTXDI_MAX_FLOAT32;
    TRACE_SURFACE(toward, ray)
    const SurfacePoint from = HitSurfacePoint(toward.CommittedInstanceID() + toward.CommittedGeometryIndex(), toward.CommittedPrimitiveIndex(),
                                              toward.CommittedTriangleBarycentrics(), toward.CommittedObjectToWorld3x4(), ray.Direction);
    RAB_Surface surface = RAB_EmptySurface();
    surface.position = from.position;
    surface.normal = from.face_normal;
#if defined(PICTURE_POINT_SCALE)
    const float error_scale = max(abs(from.position.x), max(abs(from.position.y), abs(from.position.z)));
#else
    const float error_scale = from.error_scale;
#endif
    surface.origin = LeavingOrigin(from.position, from.face_normal, error_scale);
    surface.behind = LeavingOrigin(from.position, -from.face_normal, error_scale);
    RAB_SurfaceImportanceSampleBrdf(surface, random, ray.Direction);
    ray.Origin = surface.origin;
    TRACE_SURFACE(next, ray)
    if (next.CommittedStatus() != COMMITTED_TRIANGLE_HIT) continue;
    const float3 vertex = HitSurfacePoint(next.CommittedInstanceID() + next.CommittedGeometryIndex(), next.CommittedPrimitiveIndex(),
                                          next.CommittedTriangleBarycentrics(), next.CommittedObjectToWorld3x4(), ray.Direction).position;
    const bool joined = PtVertexVisible(surface, vertex, 0.f);
    count += uint4(1u, joined ? 1u : 0u, (!joined && abs(dot(ray.Direction, across)) < 0.1f) ? 1u : 0u, (abs(dot(vertex - from.position, across)) < 1.5f) ? 1u : 0u);
  }
  picture_rows[first] = float4(count);
#elif defined(PICTURE_FIRST_RAYS)
  // The surface, its rays' start and the first ray of each of the pixel's first four paths, as long as the ones before met nothing (the
  // library goes on with the same random numbers: PT/InitialSampling.hlsli GenerateInitialSamples; a path that leaves at its first ray
  // takes no further one of `replay`). Each path's reconnection limits take theirs before its first ray (PathReconnectibility.hlsli
  // RTXDI_CalculateFootprintParameters).
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  RTXDI_PathTracerRandomContext random = RTXDI_InitializePathTracerRandomContext(
      pixel, g_Const.runtime.frameIndex, RTXDI_PT_GENERATE_INITIAL_SAMPLES_RANDOM_SEED, RTXDI_PT_GENERATE_INITIAL_SAMPLES_REPLAY_RANDOM_SEED);
  picture_rows[first * 6u] = float4(surface.position, surface.view_depth);
  picture_rows[first * 6u + 1u] = float4(surface.origin, 0.f);
  for (uint path = 0u; path < 4u; ++path) {
    RTXDI_GaussRand(1.f, 1.f, random.replayRandomSamplerState);
    RTXDI_GaussRand(1.f, 1.f, random.replayRandomSamplerState);
    float3 direction;
    RAB_SurfaceImportanceSampleBrdf(surface, random.replayRandomSamplerState, direction);
    picture_rows[first * 6u + 2u + path] = float4(direction, 0.f);
  }
#elif defined(PICTURE_SURFACE)
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), (g_Const.flags & PT_HISTORY) != 0u);
  picture_rows[first * 6u] = float4(surface.position, surface.view_depth);
  picture_rows[first * 6u + 1u] = float4(surface.origin, surface.roughness);
  picture_rows[first * 6u + 2u] = float4(surface.behind, surface.transmittance);
  picture_rows[first * 6u + 3u] = float4(surface.normal, any(surface.face_normal != 0.f) ? 1.f : 0.f);
  picture_rows[first * 6u + 4u] = float4(surface.view_direction, PtStrand(pixel) ? 1.f : 0.f);
  picture_rows[first * 6u + 5u] = float4(surface.albedo, 0.f);
#elif defined(PICTURE_SHINE_FRAME)
  // What a shiny surface's shine stands about and is ruled by.
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), (g_Const.flags & PT_HISTORY) != 0u);
  picture_rows[first * 2u] = float4(surface.shine_normal, 0.f);
  picture_rows[first * 2u + 1u] = float4(surface.shine_plane, 0.f);
#elif defined(PICTURE_DRAWS)
  // 256 of a primary's draws: the mean of its cosine^2 over the draw's density, x in front of it, y behind it.
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  RTXDI_RandomSamplerState random = RTXDI_InitRandomSampler(pixel, g_Const.runtime.frameIndex, 7u);
  float2 brought = 0.f;
  [loop]
  for (uint draw = 0u; draw < 256u; ++draw) {
    float3 direction;
    if (PT_SHINE_ON) {
      RTXDI_BrdfRaySampleProperties properties;
      PtDraw(surface, random, direction, properties);
    } else {
      RAB_SurfaceImportanceSampleBrdf(surface, random, direction);
    }
    const float cosine = dot(surface.normal, direction);
    const float density = RAB_SurfaceEvaluateBrdfPdf(surface, direction);
    if (density > 0.f) brought += ((cosine < 0.f) ? float2(0.f, 1.f) : float2(1.f, 0.f)) * (cosine * cosine / density);
  }
  picture_rows[first] = float4(brought / 256.f, 0.f, 0.f);
#elif defined(PICTURE_STENCIL)
  // Every byte of the game's stencil: whether it is a sheet's.
  picture_rows[first] = MaterialIsSheet(first & 255u) ? 1.f : 0.f;
#endif
}
