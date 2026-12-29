/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's sun: what its high-definition deferred sun shaders add to a pixel for the SUN ALONE, by how much of the sun
// arrives there. The twin of tw_point_light.hlsli and under its rules (read its header): transcribed from the shaders' DXBC
// instruction by instruction, every DXBC mad a mad(), acos and erf written out, the result precise, fp32 only, fxc and dxc
// alike. The slm half is the point light's term with the sun's direction in place of the light's and no falloff; the skin
// half is another one (wrap light and Phong with other numbers, and a lobe of light that shines through from behind).
//
// Read from C64DB947 (slm) and 00D1F51E (skin). test/tw_rt_sun_light (sun_tests.cpp) holds it against 13 of the 25
// high-definition builds: every one without multisampling, 9ECED7F8 (no shadow at all) among them. The 12 multisampled ones run
// the same steps once a sample (read, not drawn). Not here:
// - the ambient light and the sky's reflection: the game adds them in the same sum, untouched by the sun's shadow;
// - the overlay, the shroud and the water's depth: they come after that sum and take it as a whole, so they stay the
//   draw's (they need the ambient light too);
// - the low-definition builds: each of them cuts its sum at 1 (mov_sat, mad_sat, add_sat), so the sun's part has no value
//   of its own there.
// The skin's light comes in two parts because the game's shader puts its own shadow on the lobe twice. The add-on's patch puts what the
// rays bring on the whole of the sun's light once (screen_space_shadows.hpp Patch, SunDraw::whole_light): a pixel that gets K of the
// sun adds (rest + lobe) x K. At K = 1 that is the game's lit pixel.
#ifndef SRC_GAMES_TWATTILA_TW_SUN_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_TW_SUN_LIGHT_HLSLI_

#include "./tw_point_light.hlsli"

struct TwSunLight {
  float3 rest;
  float3 lobe;  // 0 for slm
};

// `surface`: the pixel as the point light's; its model must be TW_POINT_LIGHT_SLM or TW_POINT_LIGHT_SKIN, else 0 comes back.
// `sun_direction`: the way the sun's light travels (the game's constant: the middle of the disk), `sun_colour` the game's.
// `diffuse_scale`: TwPointLight's (0.004: the game's HDR; 1: its SDR constants).
// TW_POINT_LIGHT_THROUGH: `through` as TwPointLightAlong's, for slm's matte light; what the add-on's patch makes of the game's own sun
// draw (screen_space_shadows.hpp Patch, `through_sheets`).
TwSunLight TwSunLightParts(TwPointLightSurface surface, float3 sun_direction, float3 sun_colour, float3 camera_position,
                           float diffuse_scale
#if defined(TW_POINT_LIGHT_THROUGH)
                           , float through
#endif
                           ) {
  const bool hdr = diffuse_scale > 0.f && diffuse_scale < 1.f;
  float3 normal = mad(surface.channel_1.xyz, 2.f, -1.f);
  normal = normal * rsqrt(dot(normal, normal));
  float3 camera_to_pixel = surface.position - camera_position;
  camera_to_pixel = camera_to_pixel * rsqrt(dot(camera_to_pixel, camera_to_pixel));
  const float n_dot_l = dot(normal, -sun_direction);
  const float diffuse_hdr = hdr ? 0.004f : 1.f;
  precise float3 rest = 0.f;
  precise float3 lobe = 0.f;
  if (surface.model == TW_POINT_LIGHT_SLM) {
    const float3 albedo = surface.channel_2.rgb * surface.channel_2.rgb;
    const float reflectance = surface.channel_2.w;
    const float gloss = surface.channel_1.w;
    const float lit_n_dot_l = max(n_dot_l, 0.f);
#if defined(TW_POINT_LIGHT_THROUGH)
    const float matte_n_dot_l = (through > 0.f) ? SideCosine(normal, -sun_direction, through) : lit_n_dot_l;
#else
    const float matte_n_dot_l = lit_n_dot_l;
#endif
    float specular = 0.f;
    if (0.f < n_dot_l) {
      const float roughness = 1.f - gloss;
      const float view_dot_normal = dot(camera_to_pixel, normal);
      const float3 reflected = mad(normal, -(view_dot_normal + view_dot_normal), camera_to_pixel);
      const float cosine = min(max(dot(-sun_direction, reflected), -1.f), 1.f);
      const float root = sqrt(1.f - abs(cosine));
      const float poly = mad(mad(mad(abs(cosine), -0.0187292993f, 0.0742610022f), abs(cosine), -0.212114394f),
                             abs(cosine), 1.57072878f);
      const float angle = mad(poly, root, (cosine < -cosine) ? mad(root * poly, -2.f, 3.14159274f) : 0.f);
      float t = mad(gloss * gloss, hdr ? 0.995899975f : -0.000100016594f, diffuse_hdr);
      t = mad(t, 0.5f, 0.5f);
      t = mad(t, 2.f, -1.f);
      const float log_q = log2(max(mad(-t, t, 1.f), 0.001f));
      const float erfinv_b = mad(log_q, 0.346573591f, 4.54688501f);
      const float erfinv_root = sqrt(max(sqrt(mad(erfinv_b, erfinv_b, -(log_q * 4.95061684f))) - erfinv_b, 0.f));
      const float lobe_sigma = max(0.00872664619f / ((float)sign(t) * erfinv_root * 1.41421354f), 9.99999975e-05f);
      const float2 edges = (1.f / lobe_sigma) * (angle + float2(-0.00872664619f, 0.00872664619f));
      const float2 scaled = edges * 0.707106769f;
      const float2 squared = scaled * scaled;
      const float2 exponent = -squared * (mad(squared, 0.140012279f, 1.27323949f) / mad(squared, 0.140012279f, 1.f));
      const float2 erf = mad((float2)sign(edges), sqrt(1.f - exp(exponent)), 1.f);
      const float disk_share = mad(erf.y, 0.5f, -(erf.x * 0.5f));
      const float shadowing = mad(sin(roughness * 1.57079637f), min(lit_n_dot_l, 1.f) - 1.f, 1.f);
      const float back_light = exp2(log2(max(dot(-sun_direction, camera_to_pixel), 0.f)) * 10.f);
      const float rise = 1.f / rsqrt(cos(roughness * 1.53938043f)) * back_light;
      specular = mad(rise, saturate(reflectance * 60.f) - reflectance, reflectance);
      specular = specular * (shadowing * abs(disk_share));
    }
    const float3 specular_light = surface.channel_3.rgb * saturate(specular * (hdr ? 1.f : 273.f));
    const float3 diffuse_light = (1.f - max(specular, reflectance)) * (albedo * matte_n_dot_l * sun_colour) * diffuse_hdr;
    rest = mad(specular_light, sun_colour, diffuse_light);
  } else if (surface.model == TW_POINT_LIGHT_SKIN) {
    // Wrap light by channel 3's y; it reaches past the light's horizon.
    const float3 wrap = saturate(mad(n_dot_l, float3(0.8f, 0.9f, 0.3f), float3(0.3f, 0.5f, 0.3f))
                                 * float3(0.694444418f, 0.694444418f, 0.444444448f));
    const float wrap_back = saturate(1.f - mad(n_dot_l, wrap.x, 0.3f));
    const float3 wrap_tint = wrap.y * float3(0.61206597f, 0.456263006f, 0.0500000007f);
    const float3 wrap_front = mad(n_dot_l, wrap.x, wrap_back * wrap_tint);
    const float3 wrap_deep = mad(-n_dot_l, wrap.x, 1.f) * (wrap.z * float3(0.319999993f, 0.0500000007f, 0.00600000005f));
    const float3 wrapped = mad(wrap_deep, mad(-wrap_tint, wrap_back, 1.f), wrap_front) - n_dot_l;
    const float3 diffuse = diffuse_hdr * (surface.channel_2.rgb * saturate(mad(surface.channel_3.y, wrapped, n_dot_l)) * sun_colour);
    // Phong: (R.V)^(127 gloss^2 + 1.6) x channel 2's w, not cut at the horizon.
    const float light_dot_normal = dot(normal, sun_direction);
    const float3 reflected = mad(normal, -(light_dot_normal + light_dot_normal), sun_direction);
    const float exponent = mad(surface.channel_1.w * surface.channel_1.w, 127.f, 1.6f);
    const float phong = min(exp2(log2(max(dot(reflected, -camera_to_pixel), 0.f)) * exponent), 1.f) * surface.channel_2.w;
    rest = mad(diffuse_hdr * (phong * sun_colour), 2.f, diffuse * 0.9f);
    // The light through from behind: seen against the sun, on the side away from it; channel 3's z.
    const float away = saturate(light_dot_normal);
    const float against = saturate(dot(camera_to_pixel, -sun_direction));
    const float against_2 = against * against;
    const float through = surface.channel_3.z * ((away * away) * (against_2 * against_2));
    const float3 through_colour = diffuse_hdr * mad(surface.channel_3.y * sun_colour, float3(-0.3f, -1.f, -1.f), sun_colour);
    lobe = surface.channel_2.rgb * (through * through_colour) * 0.9f;
  }
  TwSunLight light;
  light.rest = rest;
  light.lobe = lobe;
  return light;
}

// The direct memory's weight of the sun at a pixel (RTXDI's target): the luminance of what the game would add there with the
// whole sun, in TwPointLight's unit. 0 for no light and for what is no number; above 0 wherever the game adds any light.
// The helper's sun texture holds other forms of both: texel (0, 0) is the way TOWARD the sun (hand over its negative, else every
// sunny surface gets 0), texel (2, 0) the colour already times diffuse_scale, which is its w (divide it out, else the matte part
// weighs 250 times too little and the sun flickers beside torches).
float SunLightWeight(TwPointLightSurface surface, float3 sun_direction, float3 sun_colour, float3 camera_position,
                     float diffuse_scale
#if defined(TW_POINT_LIGHT_THROUGH)
                     , float through
#endif
                     ) {
  const TwSunLight light = TwSunLightParts(surface, sun_direction, sun_colour, camera_position, diffuse_scale
#if defined(TW_POINT_LIGHT_THROUGH)
                                           , through
#endif
                                           );
  const float weight = dot(light.rest + light.lobe, float3(0.2126f, 0.7152f, 0.0722f));
  return (weight > 0.f) ? weight : 0.f;
}

#endif  // SRC_GAMES_TWATTILA_TW_SUN_LIGHT_HLSLI_
