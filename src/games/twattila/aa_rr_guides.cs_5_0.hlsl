/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila Ray Reconstruction's guides (anti_aliasing.hpp, at the frame's first sun light draw of the main view: the
// G-buffer bound) for the DLAA bridge: diffuse albedo (the game's ambient: albedo, gamma 2, x 1 - reflectance), specular
// albedo (the game's specular F0 with its Fresnel at this view), world normals and roughness, at the G-buffer's size.
// - F0: src: the game's point lights (tw_point_light.hlsli:103-109, slm; fa9 M10: the game PS :668-669): specular =
//   reflectance (channel 2 w) rising toward saturate(60 x reflectance), times channel 3's rgb (the specular colour); F0 =
//   reflectance x specular colour, its F90 RrSpecularAlbedo's (RRG 4.2.1). deviation: from the game's rise (to
//   saturate(60 x reflectance) along (-l.v)^10, a light-and-view term, not a view Fresnel), because the guide is
//   pre-integrated at the view alone (RRG 4.2.1's EnvBRDFApprox2 takes F0 and its own F90 rule).
// - Skin (TW_RR_MODELS: aa_rr_guides_models, Attila's, and Rome II's and Thrones' own; stencil & 15 = 3): channel 3 is its
//   mask there, alpha too, neither a specular colour nor flags, so no skin pixel is water. As its sun shaders have it
//   (592DA747): diffuse albedo the colour as it is; F0 grey, channel 2's w, its highlight's scale (2 x w x the lobe x the sun's colour). Without TW_RR_MODELS: as every
//   other surface.
// - Roughness: the traced lobe's linear roughness, sqrt(ReflectAlphaOf(1 - gloss)) (rr_specular.hlsli, the helper's
//   ReflectAlpha: the game's highlight and our rays have that width; src: RRG 3.4.4 linear roughness; NRD's guide the same
//   since a8c251a14), 0 where ReflectsAsMirror. Squared Lobe (g_reflection_squared_lobe): GlossRoughness,
//   1 - the gloss as its texture stores it; TW_RR_PLAIN_GLOSS (games whose gloss is not known to be an sRGB view's): 1 - gloss.
//   GAME_SHINE (TW_RR_GAME_SHINE: aa_rr_guides_models): GameShineRoughness, the width of the light it cleans, where no ray's lobe stands
//   in the guide [NV: RRG 3.4.4, the surface's linear roughness; RTXDI FullSample shades and tells by one number, ShadingHelpers.hlsli:33 and
//   PT/FinalShading.hlsl:206].
// - The sky (no normal: the G-buffer cleared): src: RRG 3.4.3 / 3.4.4: normal (0, 0, 0) and roughness 0; NVIDIA's
//   defaults: diffuse albedo 0.5, specular albedo 0.
// - Water (the material flag 4, written again at the reflection pass, after it is drawn: rt_core.hpp Reflections): no
//   diffuse albedo, water's specular albedo, nearly smooth (its own gloss there is no roughness; Softer Water
//   Reflections: at least g_water_roughness). Its specular albedo by g_water_guide (anti_aliasing.hpp Settings::water_guide),
//   F0 as every other surface's, reflectance x specular colour (src: the game's water PS: 0.15 in the five river and plane
//   ones, as 0x2E9F5935, 0.02 in the ten sea and lake ones, as 0x2BD86A89) under TW_RR_LATE; else 0.02):
//   0 NVIDIA's: F0 pre-integrated at water's roughness and this view as every other surface's (RRG 3.4.2 and its Appendix
//   "Specular Albedo Calculation": EnvBRDFApprox2). It takes the float roughness, as every other surface's does; the
//   roughness guide stores it in 8 bits. d_water_1210 4.11 item 4's check: equal bytes at the roughness settings.
//   1 Constant [OURS: the old guide, bare F0 (no view Fresnel), as the 8-bit guide stores 0.02 (5 / 255): kept as the
//   default for the add-ons not ported or tested with NVIDIA's (32-bit Attila, the other games' includes, R-1565's scope)]. The guide is a float now, the value the same.
//   3 Water Only: as 0 (TW_RR_LATE alone differs).
// - The specular hit distance (TW_RR_MODELS; u5 bound where the frame's reflections have written none yet): what a surface gets
//   without one, by its roughness (RrHitDistanceWithoutRay): 65504 for the sky and smooth things, which mirror the cube, 0 for
//   rough ones. The rays or the march write theirs over it.
// - TW_RR_LATE (aa_rr_late_guides.cs, right before Ray Reconstruction runs; the guides hold the sun light draws' then, or
//   on water RewriteGuides'): the water's pixels, and those drawn since the reflection pass, alone.
//   Water: both albedos and the roughness blended with the bed's by what shows through [NV: DLSS-RR Integration Guide
//   310.9.16 3.4.1: "blend albedos, normal, and roughness guides towards transparent surface values"; the blend is NVIDIA's
//   RTXPT, DenoisingGuidesBaker.hlsl:357-452: a layer's weight its throughput's average x 0.2 + 0.01, + 0.05 for the layer
//   whose depth and motion Ray Reconstruction gets, normalised]. Normal, depth and hit distance stay the water's (3.4.1,
//   3.4.3: no blend where Ray Reconstruction makes the specular motion); with no reflection traced this frame the distance under
//   it is the bed's, and the water gets its own (LATE_FILLED). The bed's throughput: BedShare. The bed's guides are
//   taken where the waves bend the view to [NV: 3.5: "Apply refraction to albedo, specular albedo, normal, roughness"], as
//   each of the game's shaders does it, by the wave's own normal, which they write for it (water_effects.hpp
//   PatchWaveNormal): the G-buffer's is another where a flat view's mirrored ray would go down into the water, which they
//   fold up first. Water without it (0, 0, 0, a shader not patched): rivers by the G-buffer's normal, seas the pixel itself.
//   Drawn since the reflection pass (the final depth is nearer than that pass's: Attila's fading things, 0xDF98CBDF,
//   which write no G-buffer; not seen with Screen Space Reflections off, which has no such pass: they keep the guides of
//   what is behind them): no hit distance of what is behind them (0, RrHitDistanceWithoutRay), and a surface of their own: the albedos
//   3.4.1 / 3.4.2 give a pixel without one (0.5, 0) and [OURS until their shader gives its own values, R-2534: a normal that
//   faces the camera and roughness 1: a matte surface, the same all over the thing, so no noise]. One whose draw wrote its own
//   surface (forward_drawn; aa_rr_surface_guides lays it over these guides right after): the pixel as it was without it, by the
//   reflection pass's depth; without that depth it stays as it is.
#include "./rr_specular.hlsli"
#ifdef TW_RR_LATE
#include "./motion.hlsli"
#endif

// The material flag that marks water (gbuffer_material's alpha x 255); 0u: none (an includer whose water never enters the
// G-buffer and whose alpha means something else).
#ifndef TW_RR_WATER_FLAG
#define TW_RR_WATER_FLAG 4u
#endif

static const float WATER_F0 = 0.02f;
static const float WATER_CONSTANT = 5.f / 255.f;
static const uint WATER_GUIDE_CONSTANT = 1u;  // anti_aliasing.hpp WATER_GUIDE_*
#if defined(TW_RR_MODELS)
static const uint SHINE_MARKS_GAME = 2u;   // anti_aliasing.hpp SHINE_MARKS_*
static const uint SHINE_MARKS_FAINT = 3u;  // as NVIDIA's, and no ray for a shine of at most 1 %
static const uint SHINE_MARKS_SHARE = 4u;  // as NVIDIA's, and none for one under 0.5 % of all the surface reflects
#endif
#ifdef TW_RR_LATE
static const uint LATE_BED = 1u;         // anti_aliasing.hpp LATE_*
static const uint LATE_SEA = 2u;
static const uint LATE_PASS_DEPTH = 4u;
static const uint LATE_FILLED = 8u;
static const uint LATE_BENT = 16u;
static const uint LATE_RIVER = 64u;
static const float RIVER_REFLECTANCE = 0.125f;  // over it a river's or plane's (0.15), else a sea's or lake's (0.02)
#endif
static const uint WATER_ALONE = 32u;  // anti_aliasing.hpp WATER_ALONE
#if defined(TW_RR_GAME_SHINE)
static const uint GAME_SHINE = 128u;  // anti_aliasing.hpp GAME_SHINE
#endif

Texture2D<float4> gbuffer_normal : register(t0);    // world normal x 0.5 + 0.5, gloss
Texture2D<float4> gbuffer_colour : register(t1);    // albedo (gamma 2), specular reflectance
Texture2D<float4> gbuffer_material : register(t2);  // rgb: the specular colour (slm); alpha: the material's flags (x 255)
#ifdef TW_RR_LATE
Texture2D<float> drawn_depth : register(t4);         // the frame's, everything drawn
Texture2D<float> pass_depth : register(t5);          // the reflection pass's: the G-buffer's surfaces, or nearer: the campaign's shroud
                                                     // (0x40BF520A) writes its own depth into that copy, not into the frame's
Texture2D<float> bed_depth : register(t6);           // before the water (anti_aliasing.hpp KeepWaterBed)
Texture2D<float4> bed_diffuse_albedo : register(t7);  // the sun light draws' guides
Texture2D<float4> bed_specular_albedo : register(t8);
Texture2D<float> bed_roughness : register(t9);
Texture2D<float4> water_refraction : register(t10);  // the water draws' picture of the bed; alpha: how far they bend it
Texture2D<uint2> forward_drawn : register(t14);      // surface_export.hpp DRAWN; unbound: 0, nothing drawn
SamplerState linear_clamp : register(s0);
// The water draws' own, as bound there (Water Clarity's in it: other numbers for the rivers than for the seas).
cbuffer lighting_VS_PS : register(b1) {
  float3 g_sea_bed_light_scatter : packoffset(c10);
  float g_refraction_light_scatter : packoffset(c10.w);
};
cbuffer OceanSharedConstants : register(b2) {
  float g_transparency_exponential_scale : packoffset(c3);
};
cbuffer sea_lighting_VS_PS : register(b3) {
  float4 g_sea_absorption : packoffset(c10);  // the seas' c10
};
#endif
RWTexture2D<float4> diffuse_albedo : register(u0);
RWTexture2D<float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);
#if defined(TW_RR_MODELS)
RWTexture2D<float> specular_hit_distance : register(u5);  // unbound: the reflections' own stays, or none is kept
#include "./water_lobe.hlsli"
// dlaa_bridge.h Shared::specular_f0: the F0 of the specular albedo above, ^(1 / 2.2); a 1 on water. Unbound: nobody asks.
RWTexture2D<unorm float4> specular_f0 : register(u6);
// The game's stencil as it is now, in g (material_id.hpp Stencil): 3 skin, 1 what the water draws over it leave, one less on what stands inside
// a ship's body once the sea is drawn (material_id.hlsli). Unbound: 0.
Texture2D<uint2> game_stencil : register(t11);
// The sun the rays take (rt_sun.cs_5_0.hlsl): texel 0 the way toward it. Unbound: 0.
Texture2D<float4> rt_sun : register(t12);
Texture2D<uint2> water_lobe : register(t13);  // Far Water From Waves (water_lobe.hlsli); unbound: 0
#include "./material_id.hlsli"
// Not precise here: only whether there is light is asked, and fxc lets precise reach back into the whole shader, whose other guides then
// round otherwise than before (test/tw_trace_guides T5).
#define precise
#include "./tw_sun_light.hlsli"
#undef precise
#endif
cbuffer guides_camera : register(b0) {
  float4x4 g_inverse_view_projection;  // as the depth was drawn (anti_aliasing.hpp GuidesCamera)
  float3 g_camera_position;
  float2 g_inverse_render_size;  // starts the next register, as GuidesCamera's padding keeps it
  float g_water_roughness;       // GuidesCamera::water_roughness (0: 0.03)
  uint g_reflection_squared_lobe;  // GuidesCamera::reflection_squared_lobe (1: Squared Lobe)
  uint g_water_guide;              // GuidesCamera::water_guide
  uint2 g_padding;                 // GuidesCamera::padding
#ifdef TW_RR_MODELS
  uint g_late_layers;              // GuidesCamera::late_layers
#endif
#if defined(TW_RR_MODELS)
  uint g_shine_marks;              // GuidesCamera::shine_marks
#endif
};

#ifdef TW_RR_LATE
// The share of the bed's light the game's water lets through at a pixel (its light output is linear in the bed's colour), by
// the reflectance it wrote: the river and plane shaders' (0.15: absorption by the height of water, scatter by the way through
// it, less their Fresnel x `fold`) or the sea and lake shaders' (0.02: absorption there and back); 0 for another's. `bend`: how
// far from the pixel the bed they show stands, in texture coordinates, a unit of the wave's normal (rivers: and of the
// refraction's alpha).
// [OURS OP-538: not in it: the campaign's shroud, which every opaque surface's colour guide has from its G-buffer (the fog: aa_rr_guides_last, over
// all of them); and foam, a white surface on the water that 3.4.1 would blend toward: its amount never leaves the game's shaders.]
float3 BedShare(float2 pixel_uv, float depth, float under, float reflectance, float n_dot_v, float fold, out float bend) {
  bend = 0.f;
  const float2 screen = pixel_uv * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float4 water = mul(float4(screen, depth, 1.f), g_inverse_view_projection);
  const float4 bed = mul(float4(screen, under, 1.f), g_inverse_view_projection);
  // The mirrored view against the view: the G-buffer's normal is the half vector between them.
  const float mirrored = max(1.f - 2.f * n_dot_v * n_dot_v, 0.f);
  const float3 scatter = max(g_sea_bed_light_scatter, 1e-6f);
  const float height = max(water.y / water.w - bed.y / bed.w, 0.f);
  if (reflectance > RIVER_REFLECTANCE && reflectance < 0.175f) {
    if ((g_late_layers & LATE_RIVER) == 0u) return 0.f;
    const float through = max(1.f / bed.w - 1.f / water.w, 0.f);
    const float fresnel = 0.15f + 0.25f * pow(max(mirrored, 1e-4f), 5.f);
    const float shore = min(4.f * height, 1.f);
    bend = shore / 120.f;
    return pow(scatter, height) * (min(pow(max(g_refraction_light_scatter, 1e-6f), through), 1.f) * (1.f - fresnel * fold * shore));
  }
  if (reflectance > 0.05f || (g_late_layers & LATE_SEA) == 0u) return 0.f;
  bend = 0.02f * min(height, 3.f);
  const float way = length(bed.xyz / bed.w - water.xyz / water.w) * g_transparency_exponential_scale;
  return exp(-2.f * way * (1.f - g_sea_absorption.rgb * g_sea_absorption.w))
         * (1.f - (0.02f + 0.453839f * pow(max(mirrored, 1e-4f), 10.f)));
}
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint2 size;
  roughness.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float4 normal = gbuffer_normal[id.xy];
  const float4 colour = gbuffer_colour[id.xy];
  const float4 material = gbuffer_material[id.xy];
  const bool sky = all(normal.xyz == 0.f);
#if defined(TW_RR_MODELS)
  const uint model = game_stencil[id.xy].g & 15u;  // four bits, as the game's reflections ask for 1
#else
  const uint model = 0u;
#endif
  const bool skin = model == 3u;
  const bool water = !sky && model <= 1u && (uint(material.a * 255.f + 0.5f) & TW_RR_WATER_FLAG) != 0u;
#ifdef TW_RR_LATE
  const float depth_now = drawn_depth[id.xy];
  const uint own_depth = forward_drawn[id.xy].x;
  const bool own_surface = own_depth != 0u && MotionDepthMatches(asfloat(own_depth), depth_now);
  if (own_surface && (g_late_layers & LATE_PASS_DEPTH) == 0u) return;
  const float depth = own_surface ? pass_depth[id.xy] : depth_now;
  const bool drawn_since = (g_late_layers & LATE_PASS_DEPTH) != 0u && depth < pass_depth[id.xy];
  if (!water && !drawn_since) return;
#else
#ifdef TW_RR_MODELS
  // This frame's guides stand, from the sun light draws: only the water drawn since is new. The stencil of the rest may be another by now.
  if (!water && (g_late_layers & WATER_ALONE) != 0u) return;
#endif
#endif
  const float3 world = normal.xyz * 2.f - 1.f;
  const float3 world_normal = (sky || dot(world, world) == 0.f) ? (float3)0.f : normalize(world);
#if defined(TW_RR_PLAIN_GLOSS)
  const float gbuffer_roughness = saturate(1.f - normal.a);
#else
  const float gbuffer_roughness = GlossReflectRoughness(normal.a, g_reflection_squared_lobe != 0u);
#endif
  float linear_roughness = ReflectGuideRoughness(gbuffer_roughness, g_reflection_squared_lobe != 0u);
#if defined(TW_RR_GAME_SHINE)
  if ((g_late_layers & GAME_SHINE) != 0u) linear_roughness = GameShineRoughness(normal.a, skin);
#endif
  const float2 uv = (float2(id.xy) + 0.5f) * g_inverse_render_size;
  const float4 on_ray = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f), g_inverse_view_projection);
#ifdef TW_RR_LATE
  if (drawn_since) {
    diffuse_albedo[id.xy] = float4(0.5f, 0.5f, 0.5f, 1.f);
    specular_albedo[id.xy] = float4(0.f, 0.f, 0.f, 1.f);
    // -2: what stands here now is not the surface the paths left a record of (the helper's rr_psr.hlsl paints none over it).
    normals[id.xy] = float4(normalize(g_camera_position - on_ray.xyz / on_ray.w), -2.f);
    roughness[id.xy] = 1.f;
    specular_hit_distance[id.xy] = RrHitDistanceWithoutRay(1.f);
    specular_f0[id.xy] = 0.f;
    return;
  }
#endif
  const float n_dot_v = dot(world_normal, normalize(g_camera_position - on_ray.xyz / on_ray.w));
  float water_roughness = max(0.0300061f, g_water_roughness);
  float3 guide_normal = world_normal;
  float guide_n_dot_v = n_dot_v;
  bool flat_waves = false;
#if defined(TW_RR_MODELS)
  // A river's mean normal and its waves' whole spread in place of the pixel's one random wave: the half vector of the view and the mirrored ray
  // folded up at the level water, the rule its own shader takes o0 by.
  const uint2 lobe_words = water ? water_lobe[id.xy] : 0u;
  const bool far_water = lobe_words.x != 0u;
  if (far_water) {
    const WaterLobe lobe = UnpackWaterLobe(lobe_words);
    const float3 view = normalize(g_camera_position - on_ray.xyz / on_ray.w);
    const float3 mirrored = reflect(-view, lobe.normal);
    guide_normal = normalize(view + float3(mirrored.x, abs(mirrored.y), mirrored.z));
    guide_n_dot_v = dot(guide_normal, view);
    water_roughness = WaterGuideRoughness(lobe);
    // Flatter Waves: the normal the ray left by, not turned up, and the mirror's roughness, 0 [NV: Godot fork 49a825d shaders/raytracing/
    // raytracing_closest_hit_common_inc.glsl:833-834, :932-933]. The game reads its cube along one ray at mip 0 there: a mirror.
    flat_waves = FlatWaves(lobe);
    if (flat_waves) {
      guide_normal = lobe.normal;
      guide_n_dot_v = max(dot(lobe.normal, view), 0.0001f);
    }
  }
#endif
  float3 water_specular = (float3)WATER_CONSTANT;
  if (water && (flat_waves || g_water_guide != WATER_GUIDE_CONSTANT)) {
#ifdef TW_RR_LATE
    water_specular = RrSpecularAlbedo(colour.a * material.rgb, water_roughness, guide_n_dot_v);
#else
    water_specular = RrSpecularAlbedo((float3)WATER_F0, water_roughness, guide_n_dot_v);
#endif
  }
#ifdef TW_RR_LATE
  // The bed's weight (0: none kept, or the sky under the water: RTXPT leaves a layer without a surface out).
  float bed_weight = 0.f;
  float2 bed_place = (float2(id.xy) + 0.5f) / size;  // the game's shaders' texture coordinates, inside the render size
  // The part of their textures the view covers: their waves bend by the same part of the view at every render size (view_share.hpp).
  const float2 drawn_share = round(1.f / g_inverse_render_size) / size;
  const float under = bed_depth[id.xy];
  if ((g_late_layers & LATE_BED) != 0u && under < 1.f) {
    // The wave's own normal, 12 bits each of x and z (PatchWaveNormal).
    const uint3 written = uint3(colour.rgb * 255.f + 0.5f);
    const bool wave_written = any(written != 0u);
    const float3 to_camera = normalize(g_camera_position - on_ray.xyz / on_ray.w);
    float2 wave = world_normal.xz;
    float fold = 1.f;
    if (wave_written) {
      wave = (float2(written.xy * 16u + uint2(written.z >> 4, written.z & 15u)) - 2048.f) / 2047.f;
      const float up = sqrt(saturate(1.f - dot(wave, wave)));
      // How far down the mirrored ray would go: the rivers' and planes' Fresnel fades with it.
      fold = saturate(1.f + 2.f * dot(to_camera, float3(wave.x, up, wave.y)) * up - to_camera.y);
    }
    // Flatter Waves: its shader darkens the bed by the normal everything else takes [NV: Godot fork 49a825d shaders/raytracing/brdf_inc.glsl:1002-1004: one
    // normal for all of it] and bends the bed's picture by the game's wave.
    if (flat_waves) fold = saturate(1.f + 2.f * dot(to_camera, guide_normal) * guide_normal.y - to_camera.y);
    float bend;
    bed_weight = (saturate(dot(BedShare(uv, depth, under, colour.a, n_dot_v, fold, bend), 1.f / 3.f)) * 0.2f + 0.01f) / 0.27f;
    float2 shift = wave * bend;
    if (colour.a > RIVER_REFLECTANCE) {
      // Its picture fills its texture at every render size (view_share.hpp draws it whole), so the view's own coordinates.
      shift *= water_refraction.SampleLevel(linear_clamp, uv, 0.f).a;
    } else if (wave_written) {
      // The seas' and lakes' shaders go back to the pixel itself where the bed there is nearer than the water.
      const float there = bed_depth[uint2(clamp((bed_place + shift * drawn_share) * size, 0.f, 1.f / g_inverse_render_size - 1.f))];
      const float4 bed = mul(float4((uv + shift) * float2(2.f, -2.f) + float2(-1.f, 1.f), there, 1.f), g_inverse_view_projection);
      const float4 surface = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), g_inverse_view_projection);
      if (length(bed.xyz / bed.w - g_camera_position) < length(surface.xyz / surface.w - g_camera_position)) shift = 0.f;
    } else {
      shift = 0.f;
    }
    bed_place = clamp(bed_place + shift * drawn_share, 0.5f / size, (1.f / g_inverse_render_size - 0.5f) / size);
  }
  const float3 specular = lerp(water_specular, bed_specular_albedo.SampleLevel(linear_clamp, bed_place, 0.f).rgb, bed_weight);
  diffuse_albedo[id.xy] = float4(RrDiffuseAlbedo(bed_weight * bed_diffuse_albedo.SampleLevel(linear_clamp, bed_place, 0.f).rgb, specular), 1.f);
  specular_albedo[id.xy] = float4(specular, 1.f);
  // The water's mark, for its mirrored layer (rr_psr.hlsl). The -1 the main build left on water under whole reflections stays with it.
  if ((g_late_layers & LATE_BENT) == 0u) normals[id.xy] = float4(guide_normal, -1.f);
  roughness[id.xy] = lerp(water_roughness, bed_roughness.SampleLevel(linear_clamp, bed_place, 0.f), bed_weight);
  if ((g_late_layers & LATE_FILLED) != 0u) specular_hit_distance[id.xy] = RrHitDistanceWithoutRay(max(0.0300061f, g_water_roughness));
  specular_f0[id.xy] = float4(pow(max(colour.a * material.rgb, 0.f), 1.f / 2.2f), 1.f);
#else
  const float3 f0 = colour.a * (skin ? (float3)1.f : material.rgb);
  const float3 specular = sky ? (float3)0.f : (water ? water_specular : RrSpecularAlbedo(f0, linear_roughness, n_dot_v));
  const float3 diffuse = skin ? colour.rgb : (water ? (float3)0.f : colour.rgb * colour.rgb * (1.f - colour.a));
  diffuse_albedo[id.xy] = float4(sky ? (float3)0.5f : RrDiffuseAlbedo(diffuse, specular), 1.f);
  specular_albedo[id.xy] = float4(specular, 1.f);
#if defined(TW_RR_MODELS)
  // Skin the sun lights by the game's own formula, turned from it too: only that gets a sun ray [NV: NRD-Sample a4f1be9
  // TraceOpaque.cs.hlsl:491, `Luminance( Ldirect ) != 0`].
  const TwPointLightSurface skin_surface = {normal, colour, material, on_ray.xyz / on_ray.w, TW_POINT_LIGHT_SKIN};
  const bool sun_lit_skin = skin && SunLightWeight(skin_surface, -rt_sun[uint2(0, 0)].xyz, 1.f, g_camera_position, 1.f) > 0.f;
  // For the whole reflections: water, whose rays keep its own normal, and what does not shine, in any channel: without F0 for NVIDIA's
  // material, without the factor of the game's second blur for its look. That factor (reflectance + a share of at least 0 of the way up
  // to saturate(60 x reflectance), x the specular colour, on skin too) is 0 only where one of the two is.
  const bool shines = colour.a > 0.f && ((skin && g_shine_marks != SHINE_MARKS_GAME) || any(material.rgb > 0.f));
  // SHINE_MARKS_FAINT: the larger of the specular albedo and of the material's Fresnel at the view, luminances, at most 0.01 [NV: RTX Remix
  // opaque_surface_material_interaction.slangh:1326-1337, rtx_options.h:816]. The Fresnel's far end is the material's own (material_shine.hlsli
  // MaterialShineFresnel), not Remix's 1, and the albedo's bias falls with it, where Remix keeps it (brdf.slangh:717-724) [OURS OP-641: the ray's
  // light is multiplied by that Fresnel]. SHINE_MARKS_SHARE: the shine's share of the reflectance
  // under 0.005 [NV: NRD-Sample a4f1be9 RaytracingShared.hlsli:499-511]; its own program draws such a shine all the same (:521 holds the matte
  // lobe's chance at 0.75). Not from f0 (the note above `coded_f0`: test/tw_trace_guides T5).
  const float3 luminance = float3(0.2126f, 0.7152f, 0.0722f);
  const float3 tint = skin ? (float3)1.f : material.rgb;
  const float head_on = colour.a * dot(tint, luminance);
  const float fresnel = head_on + (saturate((50.f * colour.a) * tint.g) - head_on) * pow(max(1.f - saturate(n_dot_v), 0.f), 5.f);
  const float shine = dot(specular, luminance);
  const bool faint = (g_shine_marks == SHINE_MARKS_FAINT && max(shine, fresnel) <= 0.01f)
                     || (g_shine_marks == SHINE_MARKS_SHARE && shine < 0.005f * (shine + dot(diffuse, luminance)));
  const float marks = MaterialId(game_stencil[id.xy].g) + (MaterialIsSheet(game_stencil[id.xy].g) ? GUIDE_SHEET : 0.f) + (sun_lit_skin ? GUIDE_LIT_BEHIND : 0.f)
                      + ((g_shine_marks != 0u && !sky && (!shines || faint)) ? NO_SHINE_MARK : 0.f);
  normals[id.xy] = float4(guide_normal, (g_shine_marks != 0u && water) ? -1.f : marks);
#else
  normals[id.xy] = float4(world_normal, 0.f);
#endif
  const float given_roughness = sky ? 0.f : (water ? water_roughness : linear_roughness);
  roughness[id.xy] = given_roughness;
#if defined(TW_RR_MODELS)
  // Today's for such water: from 0.25 on 0 would stand for the sky.
  specular_hit_distance[id.xy] = RrHitDistanceWithoutRay(far_water ? max(0.0300061f, g_water_roughness) : given_roughness);
  // Not from f0 (nor `shines` above): with a second reader of that product the driver rounds the specular albedo otherwise, 16 of 8,294,400
  // random texels by one step of 8 bits (test/tw_trace_guides T5).
  const float3 coded_f0 = pow(max(colour.a, 0.f), 1.f / 2.2f) * pow(max(skin ? (float3)1.f : material.rgb, 0.f), 1.f / 2.2f);
  specular_f0[id.xy] = float4(sky ? (float3)0.f : coded_f0, water ? 1.f : 0.f);
#endif
#endif
}
