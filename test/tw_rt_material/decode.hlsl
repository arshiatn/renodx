// rt_material.hlsli's word reader, decode and conversion at the 64 x 64 points of the truth's triangle (decode_tests.cpp).
#include "../../src/games/twattila/rt_material_forms.h"

#define MATERIAL_INPUTS TestInputs

cbuffer Parameters : register(b0) {
  uint form;
  uint mutant;       // decode_tests.cpp's Mutant
  uint map_shift;    // 1: the role map one off
  uint spare;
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
  float spare_2;
  float4 grass_middle;
  float4 grass_near;
  float4 blend_scale[9];
  float4 blend_constant[17];
};

// Every role's texture: slices 0 to 37 by MATERIAL_MAP_*, then the two decal arrays' 16 each.
Texture2DArray<float4> maps : register(t0);
SamplerState game_sampler : register(s0);

struct TestInputs {
  float4 Sample(uint map, float3 place) {
    uint slice = map + map_shift;
    if (map == MATERIAL_MAP_DECAL_DIFFUSES) slice = 38u + uint(round(place.z)) + map_shift;
    if (map == MATERIAL_MAP_DECAL_NORMALS) slice = 54u + uint(round(place.z)) + map_shift;
    return maps.SampleLevel(game_sampler, float3(place.xy, slice), 0.f);
  }
  float4 BlendScale(uint index) { return blend_scale[index]; }
  float4 BlendConstant(uint index) { return blend_constant[index]; }
};

#include "../../src/games/twattila/dlaa_helper/rt_material.hlsli"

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

  // The truth's triangle: twice the target's width and height from its first corner.
  const float2 along = (float2(id.xy) + 0.5f) / 128.f;
  const float3 weights = float3(1.f - along.x - along.y, along);
  MaterialPoint hit = MaterialUnpack(form, words, weights, weights.x * corners[0].xyz + weights.y * corners[1].xyz + weights.z * corners[2].xyz);
  if (mutant == 1u) {
    // The third vector rebuilt from two, as a mesh's own tangent frame would be.
    const float3 made = cross(hit.normal, hit.across);
    hit.along = made * (dot(made, hit.along) < 0.f ? -1.f : 1.f);
  }
  TestInputs inputs;
  MaterialDecoded decoded = MaterialDecode(inputs, form, draw, frame, hit);
  if (mutant == 2u) decoded.reflectance = 1.f;

  const MaterialSurface surface = MaterialSurfaceOf(form, decoded);
  Result result;
  result.colour = float4(decoded.colour, decoded.alpha);
  result.normal = float4(decoded.normal, decoded.gloss);
  result.specular = float4(decoded.specular, decoded.reflectance);
  result.f0 = float4(mutant == 3u ? decoded.specular : MaterialF0(form, decoded), MaterialCutOff(form));
  result.base = float4(surface.base_colour, surface.metalness);
  result.shine = float4(surface.f0, surface.roughness);
  results[id.y * 64u + id.x] = result;
}
