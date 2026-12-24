// The ground's layer boxes near the camera, in battles and on the campaign map (rigidterrain, ps30_blend): 4 layers x 2 pictures,
// colour, normal and gloss, added into three targets. The game's shader but for the mix of colour and normal (ground_blend.hlsli)
// and the weights where the map's paint has a hole. The terrain bake finds its inputs by the game's names: they stay.
// GROUND_BLEND_GAME: the game's own mix (test/tw_ground_blend's first proof). GROUND_BLEND_TEST_LEVELS: its levels.
#include "../ground_blend.hlsli"

cbuffer camera_VS_PS : register(b0) {
  float3 camera_position : packoffset(c0);
  float4x4 inv_view_projection : packoffset(c21);
  float4 g_screen_size : packoffset(c27);
  float g_vpos_texel_offset : packoffset(c28);
  float4 g_viewport_dimensions : packoffset(c29);
}

cbuffer vs_height_map_cb : register(b1) {
  float2 g_world_dimensions : packoffset(c3);
}

cbuffer ps_height_map_cb : register(b2) {
  float3 g_normal_scales : packoffset(c4);
  float g_far_tile_distance : packoffset(c5);
}

cbuffer ps_texture_array_cb : register(b3) {
  float g_light_params_texture_width : packoffset(c0);
  float4 g_blend_pixel_scale_array[400] : packoffset(c1);
  float4 g_array_section_sizes : packoffset(c401);
  float g_remapped_season : packoffset(c402);
  float g_climate_change_index : packoffset(c402.y);
  float4 g_layer_exempt_groups : packoffset(c403);
}

cbuffer ps_mapping_array : register(b4) {
  float g_array_mapping[2048] : packoffset(c0);
}

SamplerState s_normal_map_s : register(s0);
SamplerState s_blend_map_s : register(s1);
SamplerState s_index_map_s : register(s2);
SamplerState s_alpha_map_s : register(s3);
SamplerState s_depth_map_s : register(s4);
SamplerState s_lf_normal_map_s : register(s5);
SamplerState s_diffuse_array_s : register(s6);
SamplerState s_normal_array_s : register(s7);
SamplerState s_light_params_s : register(s8);
Texture2D<float4> s_depth_map : register(t0);
Texture2D<float4> s_alpha_map : register(t1);
Texture2D<float4> s_blend_map : register(t2);
Texture2D<float4> s_index_map : register(t3);
Texture2D<float4> s_normal_map : register(t4);
Texture2D<float4> s_lf_normal_map : register(t5);
Texture2D<float4> s_light_params : register(t6);
Texture2DArray<float4> t_diffuse_array : register(t7);
Texture2DArray<float4> t_normal_array : register(t8);

#define COLOR_READ_BIAS -0.66f

// A box's maps are turned by quarters.
static const float3 QUARTER_TURNS[4] = {float3(1.f, 0.f, 0.f), float3(0.f, 1.f, -1.f), float3(-1.f, 0.f, 0.f), float3(0.f, -1.f, 1.f)};

// The gloss and the detail strength of a layer: a row of texels, one a picture.
float2 ReadLightParams(float mapping, float place) {
  const float first = trunc(mapping * 4.f + place);
  const float2 lower = s_light_params.Sample(s_light_params_s, float2((first + 0.5f) / g_light_params_texture_width, 0.5f)).xy;
  const float2 upper = s_light_params.Sample(s_light_params_s, float2((first + 1.5f) / g_light_params_texture_width, 0.5f)).xy;
  return frac(place) * (upper - lower) + lower;
}

// How much of the weights lies on layers outside an exempt group.
float OutsideGroup(float4 layer_indices, float group, float4 weight) {
  return 1.f - dot(weight * (1.f - min(abs(layer_indices - group), 1.f)), 1.f);
}

void main(float4 position : SV_Position0, float2 unused : TEXCOORD0, nointerpolation float4 corners : TEXCOORD1,
          nointerpolation float2 box : TEXCOORD2, nointerpolation float4 layer_indices : TEXCOORD3, out float4 color_output : SV_Target0,
          out float4 normal_output : SV_Target1, out float4 params_output : SV_Target2) {
  const float2 pixel = position.xy + g_vpos_texel_offset;
  const float depth = s_depth_map.SampleLevel(s_depth_map_s, pixel * g_screen_size.zw, 0.f).x;
  const float4 homogeneous = mul(float4(pixel * g_viewport_dimensions.zw * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), inv_view_projection);
  const float3 world = homogeneous.xyz / homogeneous.w;

  const float2 most = max(corners.zw, corners.xy);
  const float2 least = min(corners.zw, corners.xy);
  const bool is_outside = any(most < world.xz) || any(world.xz < least);
  if (is_outside) discard;
  const float2 centered = (world.xz - least) / (most - least) - 0.5f;
  const float3 turn = QUARTER_TURNS[(int)floor(box.x + 0.1f)];
  const float2 map_uv = float2(centered.y * turn.z + centered.x * turn.x, centered.y * turn.x + centered.x * turn.y) + 0.5f;

  const float alpha = s_alpha_map.Sample(s_alpha_map_s, map_uv).x * 1.1f - 0.1f;
  if (alpha < 0.f) discard;

  float4 weight = s_blend_map.Sample(s_blend_map_s, map_uv);
#if defined(GROUND_BLEND_GAME)
  weight *= rsqrt(dot(weight, weight));
#else
  // A hole in the map's paint (all four weights 0; the game divides 0 by 0 there): the first coarser mip that has any [the pull-push of
  // Gortler et al., "The Lumigraph", SIGGRAPH 1996]. Nine mips, and two more: this read adds the sampler's bias (-2 with an upscaler) too.
  const float finest_weights = floor(max(s_blend_map.CalculateLevelOfDetail(s_blend_map_s, map_uv), 0.f));
  [branch]
  if (!(dot(weight, weight) > 0.f)) {
    [loop]
    for (float level = finest_weights + 1.f; level < 11.f && !(dot(weight, weight) > 0.f); ++level) {
      weight = s_blend_map.SampleLevel(s_blend_map_s, map_uv, level);
    }
  }
  weight *= rsqrt(max(dot(weight, weight), 1e-12f));
#endif
  const float4 has_weight = saturate((weight * alpha - 1e-5f) * 3.402823466e+38f);
  weight *= alpha;

  const uint4 layer = (uint4)(g_array_section_sizes.z
                                  * (g_climate_change_index * g_array_section_sizes.x
                                     + (g_array_section_sizes.y * g_remapped_season * g_array_section_sizes.x + box.y))
                              + layer_indices);
  const float4 mapping = float4(g_array_mapping[layer.x], g_array_mapping[layer.y], g_array_mapping[layer.z], g_array_mapping[layer.w]);
  const uint4 scale_index = (uint4)mapping;
  const float4 scales[4] = {g_blend_pixel_scale_array[scale_index.x], g_blend_pixel_scale_array[scale_index.y],
                            g_blend_pixel_scale_array[scale_index.z], g_blend_pixel_scale_array[scale_index.w]};

  const float4 tile_texel = s_normal_map.Sample(s_normal_map_s, map_uv);
  const float4 index = max(saturate(alpha * s_index_map.Sample(s_index_map_s, map_uv) / alpha) - 0.001f, 0.f);

  GroundLayers layers;
  layers.weight = weight;
  layers.fraction = frac(index * 3.f);
  layers.slice = trunc(mapping * 4.f + index * 3.f);
  layers.size = float4(scales[0].x, scales[1].x, scales[2].x, scales[3].x);
  layers.is_kept = !is_outside && !(alpha < 0.f);
  float3 colors[GROUND_LAYERS * 2];
  float3 normals[GROUND_LAYERS * 2];
  [unroll]
  for (uint i = 0u; i < GROUND_LAYERS; ++i) {
    layers.uv[i] = world.xz / layers.size[i];
    layers.uv_ddx[i] = ddx(layers.uv[i]);
    layers.uv_ddy[i] = ddy(layers.uv[i]);
    [unroll]
    for (uint picture = 0u; picture < 2u; ++picture) {
      const float3 place = float3(has_weight[i] * layers.uv[i], layers.slice[i] + picture);
      colors[i * 2u + picture] = t_diffuse_array.SampleBias(s_diffuse_array_s, place, COLOR_READ_BIAS).xyz;
      normals[i * 2u + picture] = UnpackGroundNormal(t_normal_array.Sample(s_normal_array_s, place));
    }
  }

#if defined(GROUND_BLEND_GAME)
  float3 color = 0.f;
  float3 normal = 0.f;
  [unroll]
  for (uint j = 0u; j < GROUND_LAYERS; ++j) {
    color += (layers.fraction[j] * (colors[j * 2u + 1u] - colors[j * 2u]) + colors[j * 2u]) * weight[j];
    normal += (layers.fraction[j] * (normals[j * 2u + 1u] - normals[j * 2u]) + normals[j * 2u]) * weight[j];
  }
#else
  const float4 color_levels = GroundSamplerLevels(t_diffuse_array, s_diffuse_array_s, layers);
  const float4 normal_levels = GroundSamplerLevels(t_normal_array, s_normal_array_s, layers);
  const float3 color = BlendGround(t_diffuse_array, s_diffuse_array_s, layers, color_levels, COLOR_READ_BIAS, false, colors);
  float3 normal = BlendGround(t_normal_array, s_normal_array_s, layers, normal_levels, 0.f, true, normals);
#endif
  color_output = float4(color, alpha);

  normal.z = -normal.z;
  const float3 to_camera = world - camera_position;
  normal += saturate(sqrt(dot(to_camera, to_camera)) / g_far_tile_distance) * (float3(0.f, 1.f, 0.f) - normal);
  normal *= float3(g_normal_scales.z, 1.f, g_normal_scales.z);
  normal *= rsqrt(dot(normal, normal));

  const float2 tile_slope = (tile_texel.wy + 0.5f / 255.f) * 2.f - 1.f;
  float3 tile_normal = float3(tile_slope.y * turn.y + tile_slope.x * turn.x, sqrt(max(1.f - dot(tile_slope, tile_slope), 0.f)),
                              tile_slope.y * turn.x + tile_slope.x * turn.z);
  tile_normal *= float3(g_normal_scales.y, 1.f, g_normal_scales.y);
  const float2 large_slope =
      (s_lf_normal_map.Sample(s_lf_normal_map_s, world.xz / g_world_dimensions * float2(1.f, -1.f)).wy + 0.5f / 255.f) * 2.f - 1.f;
  float3 large_normal = float3(large_slope.x * g_normal_scales.x, sqrt(max(1.f - dot(large_slope, large_slope), 0.f)),
                               -large_slope.y * g_normal_scales.x);
  large_normal *= rsqrt(dot(large_normal, large_normal));
  large_normal.xz += tile_normal.xz * rsqrt(dot(tile_normal, tile_normal));
  large_normal *= rsqrt(dot(large_normal, large_normal)) * alpha;
  normal_output = float4(normal.x + large_normal.x, large_normal.y, normal.z + large_normal.z, alpha);

  const float2 place = max(index.xy - 0.001f, 0.f) * 3.f;
  const float2 params_0 = ReadLightParams(mapping.x, place.x);
  const float2 params_1 = ReadLightParams(mapping.y, place.y);
  params_output.x = dot(float2(params_0.x, params_1.x), weight.xy);
  params_output.y = dot(float2(params_0.y, params_1.y), weight.xy);
  params_output.z = alpha * OutsideGroup(layer_indices, g_layer_exempt_groups.x, weight) * OutsideGroup(layer_indices, g_layer_exempt_groups.y, weight)
                    * OutsideGroup(layer_indices, g_layer_exempt_groups.z, weight) * OutsideGroup(layer_indices, g_layer_exempt_groups.w, weight);
  params_output.w = dot(float4(scales[0].z, scales[1].z, scales[2].z, scales[3].z), weight);

#if defined(GROUND_BLEND_TEST_LEVELS)
  color_output = color_levels;
  normal_output = normal_levels;
  params_output = max(color_levels + COLOR_READ_BIAS, 0.f);
#endif
}
