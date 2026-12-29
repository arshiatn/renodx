/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's point light: what one of its 40 deferred point-light pixel shaders (shaders/pointlight00-39) adds to a pixel
// with its point shadow lit (visibility 1). Transcribed from the shaders' DXBC (data.pack, the cmd_Decompiler dumps)
// instruction by instruction, in the same operations and order, so that fxc and dxc builds give the game's bits on
// WARP (test/tw_point_light: every variant against the game's own DXBC on the same inputs). That is a test property:
// the game's 4.1 / 5.0 DXBC carries refactoringAllowed, so a GPU driver may fuse or reorder the game's ops (not ours,
// which are precise). On a GPU what precise buys is the same value for the same sample in every pass that calls this.
// The 40 differ by:
// - the model, by the pixel: the game draws every light twice under a stencil test (ref 1, then ref 3, read mask 3;
//   O1's census), so a pixel's stencil & 3 picks it: 1 = "slm" (lit by SSAO), 3 = "skinlm" (skin: wrap light);
//   0 and 2 are lit by neither;
// - the falloff over the distance d and reach r, by the light (its draw's shader): smooth (1 - d / r)^2 or linear
//   1 - d / r;
// - highdef / lowdef: lowdef saturates what the draw writes, in slm AFTER the SSAO: saturate(lit x ssao). A caller
//   that passes ssao 1 and multiplies the SSAO in later gets saturate(lit) x ssao instead (lit 2, SSAO 0.5: the game
//   1.0, that 0.5). lowdef also has no transport to the helper yet (v32's rt_light_kinds holds the falloff only); 4b /
//   4c choose: a second bit, no DI for lowdef lights, or a stated delta;
// - ps_4_0 / gather 4.1 / 5.0, with and without "shadow": the same light; the gather ones also sample the game's point
//   shadow map V, which the game puts inside the falloff ((light x V) x falloff in slm, light x (V x falloff) in
//   skinlm). This function leaves V out, so a caller can only multiply V onto its result (after lowdef's saturate):
//   exact for a V of 0 or 1 (a ray's); a fractional V (the game's PCF) can be 1-2 ulp off, and more with lowdef.
//   Pass the light's centre as `light.xyz` (it sets the falloff distance too), not a sample on its disk.
// A real light (torch_falloff.hlsli) lights the same material through TwPointLightAlong, with its own falloff and the
// direction from its point; without lowdef's saturate, which no NVIDIA light has.
// fxc (SM4 / SM5) and dxc (SM6) alike: fp32 only, no wave intrinsics, no infinity needed. Every DXBC mad is a mad()
// and acos is written out, and the result is precise: so fxc cannot regroup a product (it did in skinlm's wrap light)
// and dxc keeps no fast fmul / fadd or Acos of its own (both cost bit-exactness). The precise reaches back into the
// caller's lines that compute the inputs: write their mads as mad() where they must match the game.
#ifndef SRC_GAMES_TWATTILA_TW_POINT_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_TW_POINT_LIGHT_HLSLI_

#if defined(TW_POINT_LIGHT_NVIDIA_SHINE)
#include "./material_shine.hlsli"
#include "./rr_specular.hlsli"
#if !defined(TW_POINT_LIGHT_PARTS)
#define TW_POINT_LIGHT_PARTS  // the shine takes the place of one of the two parts
#endif
#endif

// A pixel's stencil & 3 (TwPointLightSurface::model).
static const uint TW_POINT_LIGHT_SLM = 1u;
static const uint TW_POINT_LIGHT_SKIN = 3u;

// The G-buffer texels the light shaders read at the pixel, as stored, and the pixel's world position.
struct TwPointLightSurface {
  float4 channel_1;  // the normal x 0.5 + 0.5, gloss
  float4 channel_2;  // base colour, specular reflectance (slm: its floor; skinlm: its scale)
  float4 channel_3;  // slm: specular colour; skinlm: y the wrap light's share
  float3 position;
  uint model;  // stencil & 3
};

// The game's falloff of `light` (its position, w its reach) at `position`, and the direction from it.
float TwPointLightFalloff(float3 position, float4 light, bool linear_falloff, out float3 light_to_pixel) {
  const float3 from_light = position - light.xyz;
  const float distance_squared = dot(from_light, from_light);
  light_to_pixel = from_light * rsqrt(distance_squared);
  const float reach_left = 1.f - saturate(sqrt(distance_squared) / light.w);
  return linear_falloff ? reach_left : (reach_left * reach_left);
}

#if defined(TW_POINT_LIGHT_NVIDIA_SHINE)
// A real lamp's shine by NVIDIA's GGX (material_shine.hlsli), in units of colour x diffuse scale x falloff. The falloff holds the
// matte surface's 1 / pi (torch_falloff.hlsli), a lobe has none: x pi. Roughness and F0 as Ray Reconstruction's guide and the
// reflections take them (rr_specular.hlsli GlossRoughness, aa_rr_guides.cs_5_0.hlsl; the guide holds 0 below 0.04), alpha at
// least RTXPT's 0.0016, its form without mirrors [NV: BxDF.hlsli:744: a lamp is no mesh, a mirror's ray would never find it]. A
// normal that turns away from the view is pulled back to it [NV: RTXPT ShadingData.hlsli:225-229]; the matte light keeps the raw
// normal, as the sun and every other light here [NV: RTXDI FullSample RAB_Surface.hlsli:233; the split: Blender Cycles
// svm/closure.h].
// `lamp_tangent`: of half the angle the lamp's sphere takes up at the pixel (its radius over its distance, 1 at most), for a light draw,
// whose direction is the one from the lamp's centre [NV: Donut lighting.hlsli:123-128]; 0: a point of the sphere (the helper's samples).
// The highlight gets as wide as the lamp [REF: de Carpentier and Ishiyama, "Decima Engine: Advances in Lighting and AA", SIGGRAPH 2017,
// pages 11 to 15 and 68], written new from its formulas: the facets' density alone is taken at the point of the lamp's rim with the largest
// n.h, then the lobe is lowered by what the lamp spreads it, which knows the view's angle; the lamp is smaller for rough things in both. Not
// Donut's rule (brdf.hlsli:105-127; Karis 2013), the point toward the mirror's direction and a lowering that holds straight on alone: with
// RTXPT's masking 5 times the light at 80 degrees.
// TW_POINT_LIGHT_SPLIT (rt_di_shade.hlsl beside unified paths; the includer brings LobeShares): the light that bounces twice between the facets by
// the lobe's own table, each of the material's two parts by its own F0, as the paths' first surface has it, in place of RTXPT's fit over the mixed
// one [NV: vk_gltf_renderer 2026.12 bsdf.h.slang:517-527].
#if defined(TW_POINT_LIGHT_SPLIT)
float3 TwPointLightMatteColour(TwPointLightSurface surface);
#endif
float3 TwPointLightNvidiaShine(TwPointLightSurface surface, float3 light_to_pixel, float3 camera_position, float lamp_tangent) {
  if (!(dot(light_to_pixel, light_to_pixel) > 0.f)) return 0.f;  // no direction at the lamp's own point
  static const float EARLIER = 0.05f;
  const float3 camera_to_pixel = normalize(surface.position - camera_position);
  float3 normal = normalize(surface.channel_1.xyz * 2.f - 1.f);
  normal = normalize(normal - ((max(-EARLIER, dot(camera_to_pixel, normal) + 1e-4f) + EARLIER) / (1.f + EARLIER)) * camera_to_pixel);
  const float3 tangent = normalize(cross((abs(normal.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f), normal));
  const float3x3 basis = float3x3(tangent, cross(normal, tangent), normal);
  const float roughness = GlossRoughness(surface.channel_1.w);
  const float3 f0 = surface.channel_2.w * ((surface.model == TW_POINT_LIGHT_SKIN) ? (float3)1.f : surface.channel_3.rgb);
  const float alpha = max(roughness * roughness, 0.0016f);
  const float3 view = mul(basis, -camera_to_pixel);
  const float3 light = mul(basis, -light_to_pixel);
  float lowered = 1.f;
  if (lamp_tangent > 0.f && light.z >= MATERIAL_SHINE_LEAST_COSINE) {
    lamp_tangent = max(lamp_tangent - 0.25f * alpha, 0.001f);  // smaller for rough things [page 68, radius_tan]
    // The rim's axes round the light's direction, as long as the half angle's sine: toward the mirror's direction and beside it.
    const float half_cosine = rsqrt(1.f + lamp_tangent * lamp_tangent);
    const float3 mirrored = float3(-view.xy, view.z);
    const float along = dot(mirrored, light);
    const float3 across = mirrored - along * light;
    const float3 toward = (half_cosine * lamp_tangent * rsqrt(max(dot(across, across), 1e-12f))) * across;
    const float3 beside = cross(toward, light);
    float3 facet = view + half_cosine * light + toward;  // V + L at the rim's point toward the mirror's direction
    // (n.h)^2 = up^2 / (2 x half_square). One Newton step to its largest value, over the tangent of half the way round the rim, from 0 to
    // -f' / f'' = slope / bend: the quotient rule, with V.beside = 2 x n.v x n.beside.
    const float up = facet.z;
    const float half_square = dot(view, facet);
    const float slope = 0.5f * up * half_square * beside.z * (view.z * up - half_square);
    const float ahead = beside.z * (half_square - 2.f * view.z * up);
    const float bend = ahead * ahead + up * half_square * (0.5f * up * dot(view, toward) - half_square * toward.z);
    const float turn = 2.f * slope / max(slope * slope + bend * bend, 1e-36f);
    facet += turn * (bend * beside - slope * toward);
    const float n_dot_h = (along < half_cosine) ? normalize(facet).z : 1.f;  // 1: the lamp stands in the mirror's direction
    // The lobe's light spread over the lamp the direction was turned by: one number in both places, as Unreal's lights with a size have it
    // (SphereSinAlpha). The talk prints `light_radius` here, a length beside alpha, which has no unit; the whole lamp's radius over its distance
    // would lose up to half the light. The cosine of view and half vector is the lamp's centre's, as there.
    const float spread = alpha * alpha * (sqrt(saturate(0.5f + 0.5f * dot(view, light))) + 0.001f);
    lowered = spread / (spread + (0.25f * lamp_tangent * (3.f * alpha + lamp_tangent)));
    // MaterialShine has the density at the lamp's centre: this one in its place.
    lowered *= MaterialFacets(alpha, n_dot_h) / MaterialFacets(alpha, normalize(view + light).z);
  }
#if defined(TW_POINT_LIGHT_SPLIT)
  const MaterialSplit split = MaterialSplitOf(MaterialBrightness(TwPointLightMatteColour(surface)), f0, roughness, LobeShares(saturate(view.z), alpha));
  return 3.14159265f * lowered * MaterialShineSplit(view, light, alpha, f0, split);
#else
  return 3.14159265f * lowered * MaterialShine(view, light, alpha, f0);
#endif
}
#endif

// One light's rgb at the pixel: `light_to_pixel` the direction from it, `falloff` its share there (TwPointLightFalloff's: the
// game's), `colour` as the add-on sends it (unscaled), `diffuse_scale` the sun texture's texel 2 w (0.004: the game's HDR, g_hdr_on > 0;
// 1: its SDR constants; 0: unknown, the sun texel not written yet: do not shade, as any value outside (0, 1) takes the
// SDR constants, 250x / 273x too bright for an HDR game), `ssao` the slm pixel's SSAO (1 = without SSAO; the caller
// multiplies it later, see lowdef above), `low_def` the lowdef shaders' saturate. 0 where the model is neither slm nor
// skinlm.
// TW_POINT_LIGHT_PARTS (R-2412): the same light in two parts too, without the material's colours in the first, as a denoiser
// wants it [NV: NRD README.md "Noisy inputs", all materials de-modulated]: matte x TwPointLightMatteColour + shine is the
// value (highdef, ssao 1). The colour is left out, not divided out: a black one loses nothing.
float3 TwPointLightAlong(TwPointLightSurface surface, float3 light_to_pixel, float falloff, float3 colour, float3 camera_position,
                         float diffuse_scale, float ssao, bool low_def
#if defined(TW_POINT_LIGHT_NVIDIA_SHINE)
                         , bool nvidia_shine  // a real lamp's: its shine in the game's place, the matte light without the game's (highdef)
                         , float lamp_tangent  // for that shine
#endif
#if defined(TW_POINT_LIGHT_THROUGH)
                         , float through  // the share of slm's matte light that goes through the surface (rt_scene.hlsli SideCosine); 0: a solid
#endif
#if defined(TW_POINT_LIGHT_PARTS)
                         , out float3 matte, out float3 shine
#endif
                         ) {
  const bool hdr = diffuse_scale > 0.f && diffuse_scale < 1.f;
  float3 normal = mad(surface.channel_1.xyz, 2.f, -1.f);
  normal = normal * rsqrt(dot(normal, normal));
  float3 camera_to_pixel = surface.position - camera_position;
  camera_to_pixel = camera_to_pixel * rsqrt(dot(camera_to_pixel, camera_to_pixel));
  const float n_dot_l = dot(normal, -light_to_pixel);
  const float lit_n_dot_l = max(n_dot_l, 0.f);
#if defined(TW_POINT_LIGHT_THROUGH)
  const float matte_n_dot_l = (through > 0.f) ? SideCosine(normal, -light_to_pixel, through) : lit_n_dot_l;
#else
  const float matte_n_dot_l = lit_n_dot_l;
#endif
  // The game's diffuse x 0.004 and specular x 1 with HDR, x 1 and x 273 without.
  const float diffuse_hdr = hdr ? 0.004f : 1.f;
  precise float3 lit = 0.f;
#if defined(TW_POINT_LIGHT_PARTS)
  precise float3 matte_light = 0.f;  // as `lit`: dxc keeps their operations' order (precise on the out parameters does nothing there)
  precise float3 shine_light = 0.f;
#endif
  if (surface.model == TW_POINT_LIGHT_SLM) {
    const float3 albedo = surface.channel_2.rgb * surface.channel_2.rgb;
    const float reflectance = surface.channel_2.w;
    const float gloss = surface.channel_1.w;
    float specular = 0.f;
    if (0.f < n_dot_l) {
      const float roughness = 1.f - gloss;
      const float view_dot_normal = dot(camera_to_pixel, normal);
      const float3 reflected = mad(normal, -(view_dot_normal + view_dot_normal), camera_to_pixel);
      // acos as fxc expands it (dxc has its own Acos).
      const float cosine = clamp(dot(-light_to_pixel, reflected), -1.f, 1.f);
      const float root = sqrt(1.f - abs(cosine));
      const float poly = mad(mad(mad(abs(cosine), -0.0187292993f, 0.0742610022f), abs(cosine), -0.212114394f),
                             abs(cosine), 1.57072878f);
      const float angle = mad(poly, root, (cosine < -cosine) ? mad(root * poly, -2.f, 3.14159274f) : 0.f);
      // The lobe's width in gloss^2: lerp(diffuse_hdr, 0.9999, gloss^2) as the DXBC folds it; through [0, 1] and back,
      // then sqrt(2) erfinv(t) (Winitzki's form, a 0.140012).
      float t = mad(gloss * gloss, hdr ? 0.995899975f : -0.000100016594f, diffuse_hdr);
      t = mad(t, 0.5f, 0.5f);
      t = mad(t, 2.f, -1.f);
      const float log_q = log2(max(mad(-t, t, 1.f), 0.001f));
      const float erfinv_b = mad(log_q, 0.346573591f, 4.54688501f);
      const float erfinv_root = sqrt(max(sqrt(mad(erfinv_b, erfinv_b, -(log_q * 4.95061684f))) - erfinv_b, 0.f));
      const float lobe_sigma = max(0.00872664619f / (erfinv_root * (float)sign(t) * 1.41421354f), 9.99999975e-05f);
      // The share of the lobe over the light's half-degree disk: (erf(b) - erf(a)) / 2, erf by Winitzki's form.
      // a and b as the DXBC's float2 pairs; for b it writes itof -(0 < b), equal to sign(b) as b > 0 always.
      const float2 edges = (1.f / lobe_sigma) * (angle + float2(-0.00872664619f, 0.00872664619f));
      const float2 scaled = edges * 0.707106769f;
      const float2 squared = scaled * scaled;
      const float2 exponent = -squared * (mad(squared, 0.140012279f, 1.27323949f) / mad(squared, 0.140012279f, 1.f));
      const float2 erf = mad((float2)sign(edges), sqrt(1.f - exp(exponent)), 1.f);
      const float lobe = mad(erf.y, 0.5f, -(erf.x * 0.5f));
      const float shadowing = mad(sin(roughness * 1.57079637f), min(lit_n_dot_l, 1.f) - 1.f, 1.f);
      // Its Fresnel-like rise: (-l.v)^10 x sqrt(cos(roughness x 1.539)), towards saturate(60 x reflectance).
      const float back_light = exp2(log2(max(dot(-light_to_pixel, camera_to_pixel), 0.f)) * 10.f);
      const float rise = 1.f / rsqrt(cos(roughness * 1.53938043f)) * back_light;
      specular = mad(rise, saturate(reflectance * 60.f) - reflectance, reflectance);
      specular = specular * (shadowing * abs(lobe));
    }
    const float3 specular_light = saturate(specular * (hdr ? 1.f : 273.f)) * surface.channel_3.rgb;
    const float3 diffuse_light = (1.f - max(specular, reflectance)) * (albedo * matte_n_dot_l * colour) * diffuse_hdr;
    lit = mad(specular_light, colour, diffuse_light) * falloff * ssao;
#if defined(TW_POINT_LIGHT_PARTS)
    // [OURS] Shown through a matte colour that holds 1 - reflectance (BounceDiffuseAlbedo). At a reflectance of 1 that colour is
    // 0 and the light its limit, not 0: a denoiser's blur takes it to the pixels beside it [NV: RTXDI FullSample
    // ShadingHelpers.hlsli:44, Lambert whatever the material].
    matte_light = ((reflectance < 1.f) ? (1.f - max(specular, reflectance)) / (1.f - reflectance) : 1.f)
            * matte_n_dot_l * colour * diffuse_hdr * falloff;
    shine_light = specular_light * colour * falloff;
#endif
  } else if (surface.model == TW_POINT_LIGHT_SKIN) {
    // Phong (R.V)^(63 gloss + 1.6) x reflectance x N.L, and wrap light by channel 3's y (the albedo not squared).
    const float exponent = mad(surface.channel_1.w, 63.f, 1.6f);
    const float light_dot_normal = dot(light_to_pixel, normal);
    const float3 reflected = mad(normal, -(light_dot_normal + light_dot_normal), light_to_pixel);
    const float phong = min(exp2(exponent * log2(max(dot(reflected, -camera_to_pixel), 0.f))), 1.f);
    const float3 specular_light = lit_n_dot_l * (phong * surface.channel_2.w) * colour;
    const float3 wrap = saturate(mad(n_dot_l, float3(0.8f, 0.9f, 0.3f), float3(0.3f, 0.5f, 0.3f))
                                 * float3(0.694444418f, 0.694444418f, 0.444444448f));
    const float wrap_back = saturate(1.f - mad(n_dot_l, wrap.x, 0.3f));
    const float3 wrap_tint = wrap.y * float3(0.8f, 0.7f, 0.2f);
    const float3 wrap_front = mad(n_dot_l, wrap.x, wrap_back * wrap_tint);
    const float3 wrap_deep = mad(-n_dot_l, wrap.x, 1.f) * (wrap.z * float3(0.6f, 0.2f, 0.1f));
    const float3 wrapped = mad(wrap_deep, mad(-wrap_tint, wrap_back, 1.f), wrap_front) - n_dot_l;
    const float3 skin_diffuse = saturate(mad(surface.channel_3.y, wrapped, n_dot_l)) * surface.channel_2.rgb * colour;
    lit = mad(specular_light, diffuse_hdr, diffuse_hdr * skin_diffuse * 0.9f) * falloff;
#if defined(TW_POINT_LIGHT_PARTS)
    matte_light = saturate(mad(surface.channel_3.y, wrapped, n_dot_l)) * colour * diffuse_hdr * 0.9f * falloff;
    shine_light = specular_light * diffuse_hdr * falloff;
#endif
  }
#if defined(TW_POINT_LIGHT_NVIDIA_SHINE)
  if (nvidia_shine) {
    const float3 whole = colour * diffuse_hdr * falloff;
    const bool slm = surface.model == TW_POINT_LIGHT_SLM;
    // skinlm's matte light has no part of its shine in it; slm's gave the game's shine away, so it is made anew: Lambert
    // [NV: RTXDI FullSample RAB_Surface.hlsli:233], weighed by the game's reflectance [OURS OP-450: real light, the game's materials].
    if (slm) matte_light = matte_n_dot_l * whole;
    shine_light = (slm || surface.model == TW_POINT_LIGHT_SKIN) ? TwPointLightNvidiaShine(surface, light_to_pixel, camera_position, lamp_tangent) * whole : 0.f;
    lit = (slm ? surface.channel_2.rgb * surface.channel_2.rgb * (1.f - surface.channel_2.w) : surface.channel_2.rgb) * matte_light + shine_light;
  }
#endif
#if defined(TW_POINT_LIGHT_PARTS)
  matte = matte_light;
  shine = shine_light;
#endif
  return low_def ? saturate(lit) : lit;
}

// The game's light: TwPointLightAlong from `light` (its position, w its reach) with its draw's falloff.
float3 TwPointLight(TwPointLightSurface surface, float4 light, float3 colour, bool linear_falloff, float3 camera_position,
                    float diffuse_scale, float ssao, bool low_def
#if defined(TW_POINT_LIGHT_PARTS)
                    , out float3 matte, out float3 shine
#endif
                    ) {
  float3 light_to_pixel;
  const float falloff = TwPointLightFalloff(surface.position, light, linear_falloff, light_to_pixel);
  return TwPointLightAlong(surface, light_to_pixel, falloff, colour, camera_position, diffuse_scale, ssao, low_def
#if defined(TW_POINT_LIGHT_NVIDIA_SHINE)
                           , false, 0.f
#endif
#if defined(TW_POINT_LIGHT_THROUGH)
                           , 0.f
#endif
#if defined(TW_POINT_LIGHT_PARTS)
                           , matte, shine
#endif
                           );
}

// What TwPointLight's matte part leaves out, the pixel's matte colour as the Light Bounce's composite takes it
// (light_bounce.hlsli BounceDiffuseAlbedo); 0 without one of the two models.
float3 TwPointLightMatteColour(TwPointLightSurface surface) {
  if (surface.model == TW_POINT_LIGHT_SKIN) return surface.channel_2.rgb;
  return (surface.model == TW_POINT_LIGHT_SLM) ? surface.channel_2.rgb * surface.channel_2.rgb * (1.f - surface.channel_2.w) : 0.f;
}

#if defined(TW_POINT_LIGHT_PARTS)
// The shine's colour a denoiser's input is divided by and its output multiplied with: the reflectance straight on, never
// under 0.01 [NV: RTXDI FullSample ShadingHelpers.hlsli DemodulateSpecular, "max(0.01, specularF0)"].
float3 TwPointLightShineColour(TwPointLightSurface surface) {
  return max(0.01f, (surface.model == TW_POINT_LIGHT_SKIN) ? surface.channel_2.w : surface.channel_2.w * surface.channel_3.rgb);
}
#endif

#endif  // SRC_GAMES_TWATTILA_TW_POINT_LIGHT_HLSLI_
