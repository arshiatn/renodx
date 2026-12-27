// The terrain bake's test (tests.cpp): the game's join at a hit (dlaa_helper/rt_terrain_join.hlsli) against the G-buffer that the
// game's own join wrote, at every terrain pixel's world place; and, with POINTS, at places the frame did not draw.

cbuffer Camera : register(b0) { float4 camera[30]; }
cbuffer Weather : register(b1) { float4 weather[4]; }
cbuffer Height : register(b2) { float4 height[6]; }
cbuffer Surface : register(b3) { float4 surface[8]; }
#ifdef HITS
cbuffer Array : register(b4) { float4 array_constants[405]; }  // to g_sea_texture_index
#else
cbuffer Array : register(b4) { float4 array_constants[404]; }
#endif
cbuffer Mapping : register(b5) { float4 mapping[2048]; }
cbuffer GlobalMapping : register(b6) { float4 global_mapping[32]; }
cbuffer ShroudPs : register(b7) { float4 shroud_ps[5]; }
cbuffer Probe : register(b8) {
  float4 probe_levels[8];
  float4 probe_ranges[8];  // x: the depth's top, y: its height
  uint2 probe_size;
  float probe_sum_size;
  uint probe_join;
  uint probe_rock_blends;
  uint probe_global_blends;
  uint probe_flags;
  float probe_spread;  // a pixel's angle
}

#define FLAG_ROCK_NORMAL_WEIGHTED 1u  // planted
#define FLAG_EMPTY_THROUGH_SUMS   2u  // planted
#define FLAG_ROCK                 4u  // HITS: a rock's three targets lie over the sums, a texel a place
#define FLAG_GAME_SUMS            8u  // the game's own sums at the pixel in the levels' place
#define FLAG_SUMS_ALONE           16u  // no join: the levels' colour against the game's

Texture2DArray<float4> level_sums[3] : register(t0);
Texture2D<float4> maps[9] : register(t3);  // TERRAIN_MAP_FAR_DIFFUSE .. SNOW_NORMALS
Texture2DArray<float4> diffuse_array : register(t12);
Texture2DArray<float4> normal_array : register(t13);
Texture2D<float4> low_normal : register(t14);
Texture2D<float4> global_blend : register(t15);
Texture2D<float> level_depths[8] : register(t16);
Texture2D<float4> gbuffer[3] : register(t24);
Texture2D<float> linear_depth : register(t27);
Texture2D<float4> surfaces : register(t28);  // the geometric normal, the class
Texture2D<float4> rock_targets[3] : register(t29);
StructuredBuffer<float4> places : register(t32);
Texture2D<float4> shroud_map : register(t33);  // the game's own: the sight in its alpha
Texture2D<float4> game_sums[3] : register(t34);  // what the game's join read, a texel a pixel
SamplerState wrapped : register(s0);
SamplerState clamped : register(s1);

RWTexture2D<float4> differences : register(u0);  // base colour, normal (degrees), gloss, reflectance
RWTexture2D<float4> notes : register(u1);        // class, height error, the ground's steepness, the third target
RWStructuredBuffer<float4> point_differences : register(u2);
RWStructuredBuffer<float4> hit_answers : register(u3);

struct Inputs {
  uint unused;
  float4 Constant(uint buffer, uint index) {
    switch (buffer) {
      case 0u: return camera[index];
      case 1u: return weather[index];
      case 2u: return height[index];
      case 3u: return surface[index];
      case 4u: return array_constants[index];
      case 5u: return mapping[index];
      case 6u: return global_mapping[index];
      default: return shroud_ps[index];
    }
  }
  float4 Sample(uint map, float3 place, float level) {
    switch (map) {
      case 0u:  return maps[0].SampleLevel(wrapped, place.xy, level);
      case 1u:  return maps[1].SampleLevel(wrapped, place.xy, level);
      case 2u:  return maps[2].SampleLevel(wrapped, place.xy, level);
      case 3u:  return maps[3].SampleLevel(wrapped, place.xy, level);
      case 4u:  return maps[4].SampleLevel(wrapped, place.xy, level);
      case 5u:  return maps[5].SampleLevel(wrapped, place.xy, level);
      case 6u:  return maps[6].SampleLevel(wrapped, place.xy, level);
      case 7u:  return maps[7].SampleLevel(wrapped, place.xy, level);
      case 8u:  return maps[8].SampleLevel(wrapped, place.xy, level);
      case 9u:  return diffuse_array.SampleLevel(wrapped, place, level);
      case 10u: return normal_array.SampleLevel(wrapped, place, level);
      default:  return low_normal.SampleLevel(wrapped, place.xy, level);
    }
  }
  float4 Load(uint map, uint2 texel) { return global_blend.Load(int3(texel, 0)); }
  float2 Size(uint map) {
    uint3 size = 1u;
    switch (map) {
      case 0u:  maps[0].GetDimensions(size.x, size.y); break;
      case 1u:  maps[1].GetDimensions(size.x, size.y); break;
      case 2u:  maps[2].GetDimensions(size.x, size.y); break;
      case 3u:  maps[3].GetDimensions(size.x, size.y); break;
      case 4u:  maps[4].GetDimensions(size.x, size.y); break;
      case 5u:  maps[5].GetDimensions(size.x, size.y); break;
      case 6u:  maps[6].GetDimensions(size.x, size.y); break;
      case 7u:  maps[7].GetDimensions(size.x, size.y); break;
      case 8u:  maps[8].GetDimensions(size.x, size.y); break;
      case 9u:  diffuse_array.GetDimensions(size.x, size.y, size.z); break;
      case 10u: normal_array.GetDimensions(size.x, size.y, size.z); break;
      case 11u: low_normal.GetDimensions(size.x, size.y); break;
      default:  global_blend.GetDimensions(size.x, size.y); break;
    }
    return size.xy;
  }
  float4 SampleSum(uint sum, float3 place) {
    if (sum == 0u) return level_sums[0].SampleLevel(clamped, place, 0.f);
    if (sum == 1u) return level_sums[1].SampleLevel(clamped, place, 0.f);
    return level_sums[2].SampleLevel(clamped, place, 0.f);
  }
  float4 Level(uint level) { return probe_levels[level]; }
  float ShroudSight(float2 uv) { return shroud_map.SampleLevel(clamped, uv, 0.f).w; }
};
#define TERRAIN_INPUTS Inputs
#include "../../src/games/twattila/dlaa_helper/rt_terrain_join.hlsli"

#ifdef WHOLE_MATERIAL
// Every number of the material, for a comparison of two builds: 48 bits of a hash of them (0 and -0 the same), gloss, brightness.
float4 MaterialHash(TerrainMaterial material) {
  float parts[14] = {material.colour.x, material.colour.y, material.colour.z, material.base_colour.x, material.base_colour.y, material.base_colour.z, material.normal.x,
                     material.normal.y, material.normal.z, material.gloss, material.reflectance, material.specular.x, material.specular.y, material.specular.z};
  uint2 hash = uint2(2166136261u, 5381u);
  [unroll] for (uint part = 0u; part < 14u; ++part) {
    uint bits = asuint(parts[part]);
    bits = ((bits << 1u) == 0u ? 0u : bits);
    hash = uint2((hash.x ^ bits) * 16777619u, (hash.y * 33u) + bits);
    hash.x ^= hash.x >> 15u;
    hash.y ^= hash.y >> 13u;
  }
  return float4(hash.x >> 8u, hash.y >> 8u, material.gloss, dot(material.base_colour, 1.f / 3.f));
}
#endif

#if defined(HITS)
// test/tw_placed_materials cells ground and rock: the join's whole answer at given places. w: the footprint, negative on the sea's bed.
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint count;
  uint stride;
  places.GetDimensions(count, stride);
  if (id.x >= count) return;
  Inputs inputs = (Inputs)0;
  TerrainHit hit;
  hit.world = places[id.x].xyz;
  hit.footprint = abs(places[id.x].w);
  TerrainMaterial material = (TerrainMaterial)0;
  if (places[id.x].w < 0.f) {
    ReadTerrainSeaFloor(inputs, hit, material);
  } else {
    TerrainSums sums = AddTerrainGlobalLayer(inputs, hit, probe_global_blends, ReadTerrainSums(inputs, hit.world.xz));
    if ((probe_flags & FLAG_ROCK) != 0u) {
      TerrainSums rock;
      rock.colour = rock_targets[0][uint2(id.x, 0u)];
      rock.normal = rock_targets[1][uint2(id.x, 0u)];
      rock.gloss = rock_targets[2][uint2(id.x, 0u)];
      sums = AddTerrainTargets(sums, rock, probe_rock_blends);
    }
    material = JoinTerrain(inputs, probe_join, sums, hit);
  }
  hit_answers[3u * id.x] = float4(material.colour, material.gloss);
  hit_answers[(3u * id.x) + 1u] = float4(material.normal, material.reflectance);
  hit_answers[(3u * id.x) + 2u] = float4(material.specular, 0.f);
}
#elif !defined(POINTS)
float LevelDepth(uint level, int2 texel) {
  float depth = 0.f;
  [unroll] for (uint index = 0u; index < 8u; ++index) {
    if (index == level) {
      depth = level_depths[index].Load(int3(texel, 0));
    }
  }
  return depth;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= probe_size)) return;
  float4 surface_here = surfaces[id.xy];
  uint kind = (uint)(surface_here.w + 0.5f);
  if (kind == 0u) {
    differences[id.xy] = 0.f;
    notes[id.xy] = 0.f;
    return;
  }
  Inputs inputs = (Inputs)0;
  float2 clip = ((float2(id.xy) + 0.5f) / float2(probe_size) * float2(2.f, -2.f)) + float2(-1.f, 1.f);
  float4 at = float4(clip, 1.f, 1.f);
  float3 ray = (float3(dot(camera[21], at), dot(camera[22], at), dot(camera[23], at)) / dot(camera[24], at)) - camera[0].xyz;
  ray /= dot(ray, float3(camera[13].z, camera[14].z, camera[15].z));
  TerrainHit hit;
  hit.world = camera[0].xyz + (ray * linear_depth[id.xy]);
  float3 from_eye = hit.world - camera[0].xyz;
  hit.footprint = length(from_eye) * probe_spread / max(abs(dot(normalize(from_eye), surface_here.xyz)), 0.02f);

  TerrainSums sums = AddTerrainGlobalLayer(inputs, hit, probe_global_blends, ReadTerrainSums(inputs, hit.world.xz));
  if (kind == 3u) {
    TerrainSums rock;
    rock.colour = rock_targets[0][id.xy];
    rock.normal = rock_targets[1][id.xy];
    rock.gloss = rock_targets[2][id.xy];
    if ((probe_flags & FLAG_ROCK_NORMAL_WEIGHTED) != 0u) {
      rock.normal.xyz *= rock.normal.w;
    }
    sums = AddTerrainTargets(sums, rock, probe_rock_blends);
  }
  if ((probe_flags & FLAG_EMPTY_THROUGH_SUMS) != 0u) {
    sums.colour.w = max(sums.colour.w, 1e-9f);
  }
  if ((probe_flags & FLAG_SUMS_ALONE) != 0u) {
    float4 game_colour = game_sums[0][id.xy];
    float3 difference = abs((sums.colour.rgb / (sums.colour.w + 0.001f)) - (game_colour.rgb / (game_colour.w + 0.001f)));
    differences[id.xy] = float4(dot(difference, 1.f / 3.f), 0.f, 0.f, 0.f);
    notes[id.xy] = float4(kind, 0.f, abs(surface_here.y), 0.f);
    return;
  }
  if ((probe_flags & FLAG_GAME_SUMS) != 0u) {
    sums.colour = game_sums[0][id.xy];
    sums.normal = game_sums[1][id.xy];
    sums.gloss = game_sums[2][id.xy];
  }
  TerrainMaterial material = JoinTerrain(inputs, probe_join, sums, hit);

  float4 game_normal = gbuffer[0][id.xy];
  float4 game_colour = gbuffer[1][id.xy];
  float cosine = dot(normalize((game_normal.xyz * 2.f) - 1.f), material.normal);
  differences[id.xy] = float4(dot(abs(game_colour.rgb - material.base_colour), 1.f / 3.f), degrees(acos(clamp(cosine, -1.f, 1.f))),
                              abs(game_normal.w - material.gloss), abs(game_colour.w - material.reflectance));
#ifdef WHOLE_MATERIAL
  differences[id.xy] = MaterialHash(material);
#endif

  // The level's own height at its texel, moved along the surface to the pixel's place.
  float height_error = 1e6f;
  for (uint level = 0u; level < 8u; ++level) {
    float2 uv = TerrainLevelPlace(probe_levels[level], hit.world.xz);
    if (any(uv <= 0.f) || any(uv >= 1.f)) continue;
    int2 texel = (int2)(uv * probe_sum_size);
    float2 off = ((float2(texel) + 0.5f) / probe_sum_size) - uv;
    float2 metres = off * float2(2.f, -2.f * probe_levels[level].w) * probe_levels[level].z;
    float expected = hit.world.y - (dot(surface_here.xz, metres) / surface_here.y);
    height_error = abs((probe_ranges[level].x - (LevelDepth(level, texel) * probe_ranges[level].y)) - expected);
    break;
  }
  notes[id.xy] = float4(kind, height_error, abs(surface_here.y), dot(abs(gbuffer[2][id.xy].rgb - material.specular), 1.f / 3.f));
}
#else
// Places on the ground (w: 1): a hit there against the far form at its own place; and whether its material is whole.
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint count;
  uint stride;
  places.GetDimensions(count, stride);
  if (id.x >= count) return;
  Inputs inputs = (Inputs)0;
  TerrainHit hit;
  hit.world = places[id.x].xyz;
  hit.footprint = 0.05f;
  TerrainSums sums = ReadTerrainSums(inputs, hit.world.xz);
  if ((probe_flags & FLAG_EMPTY_THROUGH_SUMS) != 0u) {
    sums.colour.w = max(sums.colour.w, 1e-9f);
  }
  TerrainMaterial material = JoinTerrain(inputs, probe_join, sums, hit);
  // The game's formula with nothing of a layer in it: the far maps, the mask by the far map's own share.
  float4 far = ReadTerrainMap(inputs, hit, TERRAIN_MAP_FAR_DIFFUSE);
  float3 colour = sqrt(saturate(AddTerrainMask(inputs, hit, far.a * far.a, far.rgb * far.rgb)));
  float3 difference = abs(material.base_colour - colour);
  // By the numbers' bits: fxc takes tests for a number that is none out.
  float parts[8] = {material.base_colour.x, material.base_colour.y, material.base_colour.z, material.normal.x, material.normal.y, material.normal.z,
                    material.gloss, material.reflectance};
  bool is_whole = true;
  [unroll] for (uint part = 0u; part < 8u; ++part) {
    is_whole = is_whole && (asuint(parts[part]) & 0x7F800000u) != 0x7F800000u;
  }
  is_whole = is_whole && abs(dot(material.normal, material.normal) - 1.f) < 1e-3f;
  point_differences[id.x] = float4(max(difference.x, max(difference.y, difference.z)), sums.colour.w, is_whole ? 1.f : 0.f, dot(material.base_colour, 1.f / 3.f));
#ifdef WHOLE_MATERIAL
  point_differences[id.x] = MaterialHash(material);
#endif
}
#endif
