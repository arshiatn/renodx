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
// - Skin (TW_RR_MODELS: aa_rr_guides_models, Attila's; stencil & 3 = 3): channel 3 is its mask there, alpha too, neither a
//   specular colour nor flags, so no skin pixel is water. As its sun shaders have it (592DA747): diffuse albedo the colour as
//   it is; F0 grey, channel 2's w, its highlight's scale (2 x w x the lobe x the sun's colour). Without TW_RR_MODELS: as every
//   other surface.
// - Roughness: the traced lobe's linear roughness, sqrt(ReflectAlphaOf(1 - gloss)) (rr_specular.hlsli, the helper's
//   ReflectAlpha: the game's highlight and our rays have that width; src: RRG 3.4.4 linear roughness; NRD's guide the same
//   since a8c251a14), 0 below MIRROR_ROUGHNESS (traced as mirrors), Squared Lobe by g_reflection_squared_lobe.
// - The sky (no normal: the G-buffer cleared): src: RRG 3.4.3 / 3.4.4: normal (0, 0, 0) and roughness 0; NVIDIA's
//   defaults: diffuse albedo 0.5, specular albedo 0.
// - Water (the material flag 4, written again at the reflection pass, after it is drawn: rt_core.hpp Reflections): no
//   diffuse albedo, water's specular albedo, nearly smooth (its own gloss there is no roughness; Softer Water
//   Reflections: at least g_water_roughness). Its specular albedo by g_water_guide (anti_aliasing.hpp Settings::water_guide;
//   F0 0.02, src: the game's ocean PS 0x2BD79C89, its specular terms 0.02 + a lobe; water's (1.33 - 1)^2 / (1.33 + 1)^2):
//   0 NVIDIA's: F0 pre-integrated at water's roughness and this view as every other surface's (RRG 3.4.2 and its Appendix
//   "Specular Albedo Calculation": EnvBRDFApprox2). It takes the float roughness, as every other surface's does; the
//   roughness guide stores it in 8 bits. d_water_1210 4.11 item 4's check: equal bytes at the roughness settings, but one
//   step apart on Faded's mid-fade at Softer Water's 0.06.
//   1 Constant [OURS: the old guide, bare F0 (no view Fresnel), as the 8-bit guide stores 0.02 (5 / 255): kept as the
//   default for the add-ons not ported or tested with NVIDIA's (32-bit Attila, the other games' includes, R-1565's scope)].
//   2 Faded [OURS: d_water_1210 rev 14 4.10 / 4.11, an Experimental choice; RRG and NRD give no motion term]:
//   lerp(NVIDIA's, Constant, saturate(|motion| / g_water_fade_motion)), the motion t3: the AA pass's form (aa_dlaa_prepare)
//   made at the reflection pass from its depth (the water in it) and the object motion drawn so far (anti_aliasing.hpp
//   RewriteGuides; render pixels, no jitter). A non-finite motion takes the Constant end (the harness's rule; that
//   motion stores none).
#include "./rr_specular.hlsli"

// The material flag that marks water (gbuffer_material's alpha x 255); 0u: none (an includer whose water never enters the
// G-buffer and whose alpha means something else).
#ifndef TW_RR_WATER_FLAG
#define TW_RR_WATER_FLAG 4u
#endif

static const float WATER_F0 = 0.02f;
static const float WATER_CONSTANT = 5.f / 255.f;
static const uint WATER_GUIDE_CONSTANT = 1u;  // anti_aliasing.hpp WATER_GUIDE_*
static const uint WATER_GUIDE_FADED = 2u;
static const float CENSUS_EDGES[6] = {0.1f, 0.25f, 0.5f, 1.f, 2.f, 4.f};

Texture2D<float4> gbuffer_normal : register(t0);    // world normal x 0.5 + 0.5, gloss
Texture2D<float4> gbuffer_colour : register(t1);    // albedo (gamma 2), specular reflectance
Texture2D<float4> gbuffer_material : register(t2);  // rgb: the specular colour (slm); alpha: the material's flags (x 255)
Texture2D<float2> water_motion : register(t3);  // Faded's (anti_aliasing.hpp RewriteGuides; unbound otherwise)
RWTexture2D<unorm float4> diffuse_albedo : register(u0);
RWTexture2D<unorm float4> specular_albedo : register(u1);
RWTexture2D<float4> normals : register(u2);
RWTexture2D<unorm float> roughness : register(u3);
RWByteAddressBuffer water_motion_census : register(u4);  // g_water_census: a traced frame's nine counts (WriteGuides)
#if defined(TW_RR_MODELS)
// The game's stencil as it is now, in g (material_id.hpp Stencil): 3 skin, 1 what the water draws over it leave. Unbound: 0.
Texture2D<uint2> game_stencil : register(t11);
#endif
cbuffer guides_camera : register(b0) {
  float4x4 g_inverse_view_projection;  // as the depth was drawn (anti_aliasing.hpp GuidesCamera)
  float3 g_camera_position;
  float2 g_inverse_render_size;  // starts the next register, as GuidesCamera's padding keeps it
  float g_water_roughness;       // GuidesCamera::water_roughness (0: 0.03)
  uint g_reflection_squared_lobe;  // GuidesCamera::reflection_squared_lobe (1: Squared Lobe)
  uint g_water_guide;              // GuidesCamera::water_guide
  float g_water_fade_motion;       // GuidesCamera::water_fade_motion: one display pixel in render pixels
  uint g_water_census;             // GuidesCamera::water_census (1: u4 bound)
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint2 size;
  roughness.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float4 normal = gbuffer_normal[id.xy];
  const float4 colour = gbuffer_colour[id.xy];
  const float4 material = gbuffer_material[id.xy];
  const float3 albedo = colour.rgb * colour.rgb;
  const bool sky = all(normal.xyz == 0.f);
#if defined(TW_RR_MODELS)
  const bool skin = (game_stencil[id.xy].g & 3u) == 3u;
#else
  const bool skin = false;
#endif
  const bool water = !sky && !skin && (uint(material.a * 255.f + 0.5f) & TW_RR_WATER_FLAG) != 0u;
  const float3 diffuse = skin ? colour.rgb : (water ? (float3)0.f : albedo * (1.f - colour.a));
  diffuse_albedo[id.xy] = float4(sky ? (float3)0.5f : diffuse, 1.f);
  const float3 world = normal.xyz * 2.f - 1.f;
  const float3 world_normal = (sky || dot(world, world) == 0.f) ? (float3)0.f : normalize(world);
  const float gbuffer_roughness = saturate(1.f - normal.a);
  const float linear_roughness = (gbuffer_roughness < MIRROR_ROUGHNESS) ? 0.f : sqrt(ReflectAlphaOf(gbuffer_roughness, g_reflection_squared_lobe != 0u));
  const float2 uv = (float2(id.xy) + 0.5f) * g_inverse_render_size;
  const float4 on_ray = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f), g_inverse_view_projection);
  const float n_dot_v = dot(world_normal, normalize(g_camera_position - on_ray.xyz / on_ray.w));
  const float water_roughness = max(0.0300061f, g_water_roughness);
  float3 water_specular = (float3)WATER_CONSTANT;
  if (water && g_water_guide != WATER_GUIDE_CONSTANT) {
    water_specular = RrSpecularAlbedo((float3)WATER_F0, water_roughness, n_dot_v);
  }
  if (water && g_water_guide == WATER_GUIDE_FADED) {
    const float moved = length(water_motion[id.xy]);
    water_specular = lerp(water_specular, (float3)WATER_CONSTANT, isfinite(moved) ? saturate(moved / g_water_fade_motion) : 1.f);
    // A traced frame's census of that motion in display pixels a frame (bins: 0, then from 0 / 0.1 / 0.25 / 0.5 / 1 / 2 /
    // 4 up, non-finite), inside the render size (DLSS: the bridge's textures are the display's); d_water_1210 4.11 item 3.
    if (g_water_census != 0u && all(uv < 1.f)) {
      const float display_pixels = moved / g_water_fade_motion;
      uint bin = 8u;
      if (isfinite(display_pixels)) {
        bin = (display_pixels > 0.f) ? 1u : 0u;
        [unroll] for (uint edge = 0u; edge < 6u; ++edge) {
          bin += (bin != 0u && display_pixels >= CENSUS_EDGES[edge]) ? 1u : 0u;
        }
      }
      water_motion_census.InterlockedAdd(bin * 4u, 1u);
    }
  }
  const float3 f0 = colour.a * (skin ? (float3)1.f : material.rgb);
  specular_albedo[id.xy] = float4(sky ? (float3)0.f : (water ? water_specular : RrSpecularAlbedo(f0, linear_roughness, n_dot_v)), 1.f);
  normals[id.xy] = float4(world_normal, 0.f);
  roughness[id.xy] = sky ? 0.f : (water ? water_roughness : linear_roughness);
}
