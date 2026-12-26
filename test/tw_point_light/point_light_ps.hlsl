/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's pixel probe: src/games/twattila/tw_point_light.hlsli drawn as the game's point-light shaders are (fxc, at
// each variant's own target, D3D11 WARP), on their inputs: the pixel's G-buffer texels and SSAO sampled and its world
// position rebuilt as their DXBC does (these lines are the probe's, not the include's), the light from POSITION2 and its
// colour from POSITION1. Target 0: the light and the alpha the game writes; 1-3: the position and SSAO, the light and
// the colour as interpolated (the dxc probe's records). W-L1 (designs/d_r1639_1217.md 6.1): the falloff and lowdef from a
// bridge v38 kind word (kind_decode.hlsli) and its controls' mutants.
// PROBE_REAL (tests.cpp RealLights): the same surface under a real torch instead, written out here from what it must be: the light's
// numbers literal, its window, each lobe's limit; its faults by REAL_FAULT. With probe_shine its shine is RTXPT's specular reflection
// [NV: BxDF.hlsli:245-309, Microfacet.hlsli:33-38, :232-238], written out here in world space, as wide as the lamp [REF: "Decima Engine:
// Advances in Lighting and AA", SIGGRAPH 2017, pages 11 to 15 and 68].
#if defined(PROBE_REAL)
#define TW_POINT_LIGHT_PARTS 1
#endif
#include "./kind_decode.hlsli"

cbuffer camera_VS_PS : register(b0) {
  float3 camera_position : packoffset(c0);
  float4x4 inv_view_projection : packoffset(c21);
  float4 g_screen_size : packoffset(c27);
  float g_vpos_texel_offset : packoffset(c28);
}

cbuffer point_light_PS : register(b2) {
  float4 g_viewport_offset_scale : packoffset(c0);
}

cbuffer probe : register(b4) {
  float probe_diffuse_scale;  // the sun texture's texel 2 w
  uint probe_linear;
  uint probe_low_def;
  uint probe_model;           // TW_POINT_LIGHT_*; 0: probe_models' per pixel
  uint probe_squared_albedo;  // a control: channel 2's rgb squared
  uint probe_kind;            // W-L1: the light's v38 kind word
  uint probe_decode;          // 0: probe_linear / probe_low_def as given (W1); else kind_decode.hlsli's DECODE_*
  float probe_brightness;     // PROBE_REAL: Torch Brightness
  uint probe_no_occlusion;    // PROBE_REAL: the frame asked Path-Traced Torch Light
  uint probe_shine;           // PROBE_REAL: the torches shine by NVIDIA's lobe
  float probe_radius;         // PROBE_REAL: the lamp's, for that lobe
}

SamplerState s_ssao : register(s0);
SamplerState gbuffer_channel_1_sampler : register(s1);
SamplerState gbuffer_channel_2_sampler : register(s2);
SamplerState gbuffer_channel_3_sampler : register(s3);
SamplerState gbuffer_channel_4_sampler : register(s4);
Texture2D<float4> gbuffer_channel_1 : register(t0);
Texture2D<float4> gbuffer_channel_2 : register(t1);
Texture2D<float4> gbuffer_channel_3 : register(t2);
Texture2D<float4> gbuffer_channel_4 : register(t3);
Texture2D<float4> ssao_texture : register(t4);
Texture2D<uint> probe_models : register(t6);

void main(float4 v0 : SV_Position0, float4 v1 : TEXCOORD0, float4 v2 : POSITION1, float4 v3 : POSITION2,
          out float4 o0 : SV_Target0, out float4 o1 : SV_Target1, out float4 o2 : SV_Target2,
          out float4 o3 : SV_Target3) {
  const float2 pixel = g_vpos_texel_offset + v0.xy;
  const float2 uv = g_screen_size.zw * pixel;
  TwPointLightSurface surface;
  surface.channel_1 = gbuffer_channel_1.SampleLevel(gbuffer_channel_1_sampler, uv, uv.y);
  surface.channel_2 = gbuffer_channel_2.SampleLevel(gbuffer_channel_2_sampler, uv, uv.y);
  surface.channel_3 = gbuffer_channel_3.SampleLevel(gbuffer_channel_3_sampler, uv, uv.y);
  const float depth = gbuffer_channel_4.SampleLevel(gbuffer_channel_4_sampler, uv, uv.y).x;
  const float ssao = ssao_texture.Sample(s_ssao, uv).x;
  // mad() as the DXBC has them: TwPointLight's precise result reaches back into these lines.
  const float2 view = mad(pixel, g_screen_size.zw, -g_viewport_offset_scale.xy) / g_viewport_offset_scale.zw;
  const float4 world = mul(float4(mad(view, float2(2.f, -2.f), float2(-1.f, 1.f)), depth, 1.f), inv_view_projection);
  surface.position = world.xyz / world.w;
  surface.model = (probe_model != 0u) ? probe_model : probe_models.Load(int3(v0.xy, 0));
  if (probe_squared_albedo != 0u) {
    surface.channel_2.rgb = surface.channel_2.rgb * surface.channel_2.rgb;
  }
  const bool linear_falloff = (probe_decode != 0u) ? KindLinear(probe_kind) : (probe_linear != 0u);
  const bool low_def = (probe_decode != 0u) ? KindLowDef(probe_kind, surface.model, probe_decode) : (probe_low_def != 0u);
#if defined(PROBE_REAL)
  float3 matte, shine;
  const float3 to_pixel = surface.position - v3.xyz;
  const float light_distance = length(to_pixel);
  TwPointLightAlong(surface, to_pixel / light_distance, 1.f, v2.xyz, camera_position, probe_diffuse_scale, 1.f, false, matte, shine);
  matte *= TwPointLightMatteColour(surface);
  if (probe_shine != 0u) {
    const float3 light = v2.xyz * ((probe_diffuse_scale < 1.f) ? 0.004f : 1.f);
    const float3 view = normalize(camera_position - surface.position);
    const float3 toward = -to_pixel / light_distance;
    float3 normal = normalize(surface.channel_1.xyz * 2.f - 1.f);
    if (surface.model == TW_POINT_LIGHT_SLM) {
      matte = max(dot(normal, toward), 0.f) * light * TwPointLightMatteColour(surface);
    }
    normal = normalize(normal + (max(-0.05f, -dot(view, normal) + 1e-4f) + 0.05f) / 1.05f * view);  // [NV: ShadingData.hlsli:225-229]
#if REAL_FAULT == 6
    const float roughness = 1.f - surface.channel_1.w;
#else
    const float roughness = (surface.channel_1.w <= 0.0031308f) ? (1.f - 12.92f * surface.channel_1.w) : (1.055f - 1.055f * pow(surface.channel_1.w, 1.f / 2.4f));
#endif
    const float alpha = max(roughness * roughness, 0.0016f);
#if REAL_FAULT == 7
    const float tangent = 0.f;
#elif REAL_FAULT == 8  // the lamp's radius in metres, not over its distance
    const float tangent = max(min(probe_radius, 1.f) - alpha / 4.f, 0.001f);
#elif REAL_FAULT == 11  // the lamp not made smaller for rough things
    const float tangent = min(probe_radius / light_distance, 1.f);
#else
    const float tangent = max(min(probe_radius / light_distance, 1.f) - alpha / 4.f, 0.001f);
#endif
    // The talk's rule by the textbook (pages 11 to 13): f = p^2 / q, p = n.(V + L), q = |V + L|^2 over x, the tangent of half the way round
    // the lamp's rim; one Newton step from x = 0, the point toward the mirror's direction. The rest of the lobe at the lamp's centre (page 68).
    const float2 half_angle = float2(1.f, tangent) / sqrt(1.f + tangent * tangent);
    const float3 mirrored = 2.f * dot(normal, view) * normal - view;
    const float along = dot(mirrored, toward);
    const float3 ahead = normalize(mirrored - along * toward);
    const float3 beside = cross(ahead, toward);
    const float3 first = view + half_angle.x * toward + half_angle.y * ahead;
    const float p = dot(normal, first);
    const float q = dot(first, first);
    const float p_1 = 2.f * half_angle.y * dot(normal, beside);
    const float q_1 = 4.f * half_angle.y * dot(view, beside);
    const float p_2 = -4.f * half_angle.y * dot(normal, ahead);
    const float q_2 = -8.f * half_angle.y * dot(view, ahead);
    const float f_1 = (2.f * p * p_1 - p * p * q_1 / q) / q;
    const float f_2 = (2.f * p_1 * p_1 + 2.f * p * p_2 - (4.f * p * p_1 * q_1 + p * p * q_2) / q + 2.f * p * p * q_1 * q_1 / (q * q)) / q;
#if REAL_FAULT == 9
    const float step_x = 0.f;
#else
    const float step_x = clamp(-f_1 / ((f_2 != 0.f) ? f_2 : 1.f), -1e6f, 1e6f);
#endif
    const float3 rim = half_angle.x * toward + half_angle.y * ((1.f - step_x * step_x) * ahead + 2.f * step_x * beside) / (1.f + step_x * step_x);
    const float3 aimed = (along < half_angle.x) ? rim : mirrored;
#if REAL_FAULT == 10  // the whole lobe at the turned direction, not its density alone
    const float3 centre = aimed;
#else
    const float3 centre = toward;
#endif
    const float3 facet = normalize(view + centre);
    const float n_v = dot(normal, view);
    const float n_l = dot(normal, centre);
    const float n_h = (along < half_angle.x) ? dot(normal, normalize(view + aimed)) : 1.f;
    const float square = alpha * alpha;
    const float spread = 1.f + 0.25f * tangent * (3.f * alpha + tangent) / (square * (dot(view, normalize(view + toward)) + 0.001f));
    const float base = (n_h * square - n_h) * n_h + 1.f;
    const float2 cosines = max(float2(n_v, n_l), 1e-6f);
    const float2 masking = 0.5f * (sqrt(1.f + square * max(1.f - cosines * cosines, 0.f) / (cosines * cosines)) - 1.f);
    const float3 f0 = surface.channel_2.w * ((surface.model == TW_POINT_LIGHT_SKIN) ? float3(1.f, 1.f, 1.f) : surface.channel_3.rgb);
    const float3 fresnel = f0 + (saturate(50.f * f0.g) - f0) * pow(max(1.f - dot(view, facet), 0.f), 5.f);
    shine = 0.f;
    if (min(n_v, n_l) >= 1e-6f) {
      shine = light * (1.f + f0 * lerp(0.2f * alpha, 0.32f * alpha + 1.94f * square, n_v)) * fresnel
              * (square / (base * base) / (1.f + masking.x + masking.y) * 0.25f / n_v) / spread;  // the lobe's 1 / pi and the falloff's cancel
#if REAL_FAULT == 5
      shine /= 3.14159265f;
#endif
    }
  }
  const float share = light_distance / v3.w;
#if REAL_FAULT == 1
  const float window = 1.f;
#else
  const float window = max(0.f, 1.f - pow(share, 4.f));
#endif
#if REAL_FAULT == 2
  const float fit = linear_falloff ? 0.0131040977f : 0.0256234743f;
#else
  const float fit = linear_falloff ? 0.0256234743f : 0.0131040977f;
#endif
  const float real_falloff = fit * v3.w * v3.w / dot(to_pixel, to_pixel) * window * window * probe_brightness;
  matte *= real_falloff;
  shine *= real_falloff;
  const float3 luminance = float3(0.2126f, 0.7152f, 0.0722f);
#if REAL_FAULT == 3
  float3 light = (matte + shine) * min(1.f, 1000.f / max(dot(matte + shine, luminance), 1.0000153e-6f));
#elif REAL_FAULT == 4
  float3 light = matte + shine;
#else
  float3 light = matte * min(1.f, 1000.f / max(dot(matte, luminance), 1.0000153e-6f))
                 + shine * min(1.f, 1000.f / max(dot(shine, luminance), 1.0000153e-6f));
#endif
  if (surface.model == TW_POINT_LIGHT_SLM && probe_no_occlusion == 0u) light *= ssao;
#else
  const float3 light = TwPointLight(surface, v3, v2.xyz, linear_falloff, camera_position, probe_diffuse_scale, ssao, low_def);
#endif
  float alpha = 0.f;
  if (surface.model == TW_POINT_LIGHT_SLM) {
    alpha = low_def ? saturate(ssao) : ssao;
  } else if (surface.model == TW_POINT_LIGHT_SKIN) {
    alpha = 1.f;
  }
  o0 = float4(light, alpha);
  o1 = float4(surface.position, ssao);
  o2 = v3;
  o3 = v2;
}
