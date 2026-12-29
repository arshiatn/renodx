// rt_material.hlsli's word reader, decode and conversion at the 64 x 64 points of the truth's triangle (decode_tests.cpp).
#include "../../src/games/twattila/rt_material_forms.h"

#define MATERIAL_INPUTS TestInputs

cbuffer Parameters : register(b0) {
  uint form;
  uint mutant;       // decode_tests.cpp's MUTANT_*
  uint map_shift;    // 1: the role map one off
  uint missing;      // decode_tests.cpp's MISSING_*: a map + 1 that is not there
  uint4 low[3];
  uint4 high[3];
  uint4 instance_words[4];
  float4 own_rows[3];
  float4 placement[3];
  float4 corners[3];
  float3 camera;
  float time;
  float2 wind;
  float snow;
  uint rain;
  float rain_gloss;
  float rain_specular;
  float sail_scale;
  float gamma;
  uint unlit;
  uint dissolves;
  uint untextured;
  float campaign_tree_fade;
  float2 tile_interval;
  float2 grass_far_scale;
  float4 decal_rect;
  float4 faction[4];
  float4 tints[3];
  float4 cloth_front;
  float4 cloth_back;
  float2 grass_middle_normal;
  float grass_far_addition;
  float tree_begin;
  float4 grass_middle;
  float4 grass_near;
  float3 tree_camera;
  float tree_end;
  float4 blend_scale[9];
  float4 blend_constant[17];
  float2 grass_alpha;
  float grass_fade;
  float padding;
  float4 shroud_bounds;
  float2 shroud_inset;
  float shroud;
  uint shroud_wraps;
};

// Every role's texture: slices 0 to 37 by MATERIAL_MAP_*, then the two decal arrays' 16 each.
Texture2DArray<float4> maps : register(t0);
SamplerState game_sampler : register(s0);
Texture2D<float4> shroud_map : register(t1);  // the game's own: A8
SamplerState shroud_clamp : register(s1);
SamplerState shroud_wrap : register(s2);

struct TestInputs {
  float4 Sample(uint map, float3 place, float unit_level);
  float4 BlendScale(uint index) { return blend_scale[index]; }
  float4 BlendConstant(uint index) { return blend_constant[index]; }
  float ShroudSight(float2 uv) { return (shroud_wraps != 0u) ? shroud_map.SampleLevel(shroud_wrap, uv, 0.f).w : shroud_map.SampleLevel(shroud_clamp, uv, 0.f).w; }
};

#include "../../src/games/twattila/dlaa_helper/rt_material.hlsli"

static const uint MUTANT_BITANGENT = 1u;  // the third vector rebuilt from two, as a mesh's own tangent frame would be
static const uint MUTANT_REFLECTANCE = 2u;
static const uint MUTANT_F0 = 3u;
static const uint MUTANT_FIRE = 4u;  // D6
static const uint MUTANT_HALF_FIRE = 5u;
static const uint MUTANT_LEVELS = 6u;  // D8
static const uint MUTANT_MATTE = 7u;   // D4b: `base` holds the unified's matte colour
static const uint MUTANT_MATTE_BY_F0 = 8u;
static const uint MUTANT_SKIN_DIELECTRIC = 9u;  // D4
static const uint MUTANT_SKIN_LESS = 10u;
static const uint MUTANT_GRASS_LEGACY = 11u;
static const uint MUTANT_SECOND_AT_FIRST_UV = 12u;  // the second colour map: at the first UV,
static const uint MUTANT_SECOND_LAST = 13u;         // behind the fire and the snow,
static const uint MUTANT_SECOND_SRGB = 14u;         // read as an sRGB one

static uint decode_pass = 0u;
// D6's: the second decode is without the glow, the fire map's x; and where the first one read the fire first.
static bool no_glow = false;
static float2 fire_uv = -1.f;
static float2 first_uv = 0.f;
static float3 second_colour = 1.f;
// D8's: what each of three decodes read, xy where, z at which level.
static const uint READS = 32u;
static uint reads = 0u;
static uint read_maps[3u * READS];
static float3 read_places[3u * READS];

float4 TestInputs::Sample(uint map, float3 place, float unit_level) {
  if (mutant == MUTANT_LEVELS && reads < READS && unit_level != MATERIAL_FINEST) {
    read_maps[decode_pass * READS + reads] = map;
    read_places[decode_pass * READS + reads] = float3(place.xy, unit_level);
    ++reads;
  }
  if ((missing & 0xFFu) == map + 1u) {
    return ((missing & 0x200u) != 0u) ? 0.f : MaterialMissing(map, (missing & 0x100u) == 0u, float3(0.2f, 0.3f, 0.4f));
  }
  const bool second = map == MATERIAL_MAP_SECOND_COLOUR;
  if (second && mutant == MUTANT_SECOND_AT_FIRST_UV) place.xy = first_uv;
  uint slice = map + map_shift;
  if (map == MATERIAL_MAP_DECAL_DIFFUSES) slice = 38u + uint(round(place.z)) + map_shift;
  if (map == MATERIAL_MAP_DECAL_NORMALS) slice = 54u + uint(round(place.z)) + map_shift;
  float4 texel = maps.SampleLevel(game_sampler, float3(place.xy, slice), 0.f);
  if (map == MATERIAL_MAP_FIRE) {
    if (fire_uv.x == -1.f) fire_uv = place.xy;
    if (no_glow) texel.x = 0.f;
  }
  if (second && mutant == MUTANT_SECOND_LAST) {
    second_colour = texel.rgb;
    texel = 1.f;
  }
  if (second && mutant == MUTANT_SECOND_SRGB) texel.rgb = (texel.rgb <= 0.04045f) ? texel.rgb / 12.92f : pow((texel.rgb + 0.055f) / 1.055f, 2.4f);
  return texel;
}

struct Result {
  float4 colour;    // alpha
  float4 normal;    // gloss
  float4 specular;  // reflectance
  float4 f0;        // the cut-off
  float4 base;      // metalness
  float4 shine;     // its F0 and roughness
};
RWStructuredBuffer<Result> results : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  MaterialWords words;
  uint i;
  for (i = 0u; i < 3u; ++i) {
    words.low[i] = low[i];
    words.high[i] = high[i];
    words.rows[i] = own_rows[i];
  }
  for (i = 0u; i < 4u; ++i) words.instance[i] = instance_words[i];
  words.placement = float3x3(placement[0].xyz, placement[1].xyz, placement[2].xyz);

  MaterialFrame frame;
  frame.camera = camera;
  frame.time = time;
  frame.wind = wind;
  frame.snow = snow;
  frame.rain = rain != 0u;
  frame.rain_gloss = rain_gloss;
  frame.rain_specular = rain_specular;
  frame.grass_fade = grass_fade;
  frame.shroud.enabled = shroud > 0.5f;
  frame.shroud.bounds = shroud_bounds;
  frame.shroud.inset = shroud_inset;

  MaterialDraw draw;
  draw.unlit = unlit != 0u;
  draw.dissolves = dissolves != 0u;
  draw.untextured = untextured != 0u;
  draw.tile_interval = tile_interval;
  draw.decal_rect = decal_rect;
  for (i = 0u; i < 4u; ++i) draw.faction[i] = faction[i].rgb;
  for (i = 0u; i < 3u; ++i) draw.tints[i] = tints[i].rgb;
  draw.cloth_front = cloth_front.rgb;
  draw.cloth_back = cloth_back.rgb;
  draw.sail_scale = sail_scale;
  draw.gamma = gamma;
  draw.campaign_tree_fade = campaign_tree_fade;
  draw.grass_far_addition = grass_far_addition;
  draw.grass_far_scale = grass_far_scale;
  draw.grass_middle = grass_middle;
  draw.grass_middle_normal = grass_middle_normal;
  draw.grass_near = grass_near.xyz;
  draw.grass_alpha = grass_alpha;
  draw.tree_camera = tree_camera;
  draw.tree_range = float2(tree_begin, tree_end);

  // The truth's triangle: twice the target's width and height from its first corner.
  const float2 along = (float2(id.xy) + 0.5f) / 128.f;
  const float3 weights = float3(1.f - along.x - along.y, along);
  const uint kind = form & MATERIAL_KIND;
  MaterialPoint hit = MaterialUnpack(form, words, weights, weights.x * corners[0].xyz + weights.y * corners[1].xyz + weights.z * corners[2].xyz);
  first_uv = hit.uv.xy;
  if (mutant == MUTANT_BITANGENT) {
    const float3 made = cross(hit.normal, hit.across);
    hit.along = made * (dot(made, hit.along) < 0.f ? -1.f : 1.f);
  }

  // D6. What the fire map's x adds to the colour (D1's, the game's own) is FireWeight's glow, (0.53, 0.07, -0.12) x the rest: its
  // red against FireWeight of the inputs a hit hands on. Without what comes after the fire: a leaf's tint and crown (and the
  // weather, the campaign's colours: HiddenParameters).
  const bool fire = mutant == MUTANT_FIRE || mutant == MUTANT_HALF_FIRE;
  if (fire) {
    if (kind == MATERIAL_KIND_LEAF) hit.uv.z = 1.f;
    for (i = 0u; i < 3u; ++i) draw.tints[i] = 1.f;
  }
  // D8. A step of the hit on each of the three planes a map can lie on, first UV, second and world. A plane's level is the log2 of
  // its step: every map's must be that of the area its own place covers. (Still air: the wind moves a blend's place by a texel.)
  static const float3 STEPS = float3(1.f / 4096.f, 1.f / 2048.f, 1.f / 64.f);
  const bool levels = mutant == MUTANT_LEVELS;
  if (levels) {
    if (kind == MATERIAL_KIND_BLEND) hit.colour.w = 0.f;
    hit.level = log2(STEPS.x);
    hit.leaf_level = hit.level;
    hit.second_level = log2(STEPS.y);
    hit.world_level = log2(STEPS.z);
  }
  TestInputs inputs;
  MaterialDecoded decoded = (MaterialDecoded)0;
  MaterialDecoded second = (MaterialDecoded)0;
  uint counts[3] = {0u, 0u, 0u};
  const uint passes = levels ? 3u : fire ? 2u : 1u;
  [loop] for (decode_pass = 0u; decode_pass < passes; ++decode_pass) {
    MaterialPoint at = hit;
    if (levels) {
      const float2 to = float2(decode_pass == 1u ? 1.f : 0.f, decode_pass == 2u ? 1.f : 0.f);
      at.uv.xy += STEPS.x * to;
      if ((form & (MATERIAL_TILED_DIRT | MATERIAL_SECOND_COLOUR)) != 0u) at.uv.zw += STEPS.y * to;
      at.place.xz += STEPS.z * to;
    }
    no_glow = fire && decode_pass == 1u;
    reads = 0u;
    const MaterialDecoded made = MaterialDecode(inputs, form, draw, frame, at);
    counts[decode_pass] = reads;
    if (decode_pass == 0u) decoded = made;
    else second = made;
  }

  Result result = (Result)0;
  if (fire) {
    if (mutant == MUTANT_HALF_FIRE) decoded.fire.burn *= 0.5f;
    const float3 glow = float3(0.53f, 0.07f, -0.12f);
    const float red = (decoded.colour.r - second.colour.r) / glow.r;
    const bool clipped = max(decoded.colour.r, max(decoded.colour.g, decoded.colour.b)) >= 1.f || max(second.colour.r, max(second.colour.g, second.colour.b)) >= 1.f;
    result.colour = float4(red * dot(max(glow, 0.f), MATERIAL_LUMINANCE), FireWeight(decoded.fire_form, decoded.fire), clipped ? 1.f : 0.f, decoded.dissolves ? 1.f : 0.f);
    // (Grass's glow a hit leaves out.)
    const bool burns = fire_uv.x != -1.f && kind != MATERIAL_KIND_GRASS;
    const float2 uv_off = burns ? abs(FireUv(decoded.fire_form, hit.uv.xy) - fire_uv) : 0.f;
    result.normal = float4(max(uv_off.x, uv_off.y), decoded.fade, burns ? 1.f : 0.f, 0.f);
  } else if (levels) {
    result.normal.x = float(counts[0]);  // B3
    for (i = 0u; i < min(counts[0], min(counts[1], counts[2])); ++i) {
      const float2 across = read_places[READS + i].xy - read_places[i].xy;
      const float2 down = read_places[2u * READS + i].xy - read_places[i].xy;
      // (A step over a layer's edge, or to a far tree's other view: another map, or a leap.)
      const float leap = max(max(abs(across.x), abs(across.y)), max(abs(down.x), abs(down.y)));
      if (read_maps[READS + i] != read_maps[i] || read_maps[2u * READS + i] != read_maps[i] || leap > 0.1f) continue;
      const float level = 0.5f * log2(abs(across.x * down.y - across.y * down.x));
      const float off = min(abs(read_places[i].z - level), 1e9f);  // (none is the largest of all)
      if (!(off <= result.colour.x)) result.colour.xw = float2(off, read_maps[i]);
      result.colour.y = max(result.colour.y, abs(hit.level - level));
      result.colour.z += 1.f;
    }
  } else {
    if (mutant == MUTANT_REFLECTANCE) decoded.reflectance = 1.f;
    if (mutant == MUTANT_SECOND_LAST) decoded.colour *= second_colour;
    MaterialSurface surface = MaterialSurfaceOf(form, decoded);
    const float3 f0 = MaterialF0(form, decoded);
    if (mutant == MUTANT_MATTE_BY_F0) surface = MaterialConvert(decoded.colour, 1.f - max(f0.r, max(f0.g, f0.b)), f0, decoded.gloss);  // Donut's weight
    if (mutant == MUTANT_SKIN_DIELECTRIC) surface = MaterialConvert(decoded.colour, 1.f, MATERIAL_DIELECTRIC, decoded.gloss);
    if (mutant == MUTANT_SKIN_LESS) surface = MaterialConvert(decoded.colour, 1.f - decoded.reflectance, f0, decoded.gloss);
    if (mutant == MUTANT_GRASS_LEGACY) {
      decoded.gloss = 0.3f;
      surface = MaterialSurfaceOf(MATERIAL_KIND_FLOOR, decoded);
    }
    result.colour = float4(decoded.colour, decoded.alpha);
    result.normal = float4(decoded.normal, decoded.gloss);
    result.specular = float4(decoded.specular, decoded.reflectance);
    result.f0 = float4(mutant == MUTANT_F0 ? decoded.specular : f0, MaterialCutOff(form));
    result.base = float4((mutant == MUTANT_MATTE || mutant == MUTANT_MATTE_BY_F0) ? surface.diffuse : surface.base_colour, surface.metalness);
    result.shine = float4(surface.f0, surface.roughness);
  }
  results[id.y * 64u + id.x] = result;
}
