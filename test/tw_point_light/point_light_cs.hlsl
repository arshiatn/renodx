/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's compute probe: src/games/twattila/tw_point_light.hlsli per record, as the helper would run it (dxc cs_6_5
// -O3, D3D12 WARP; fxc cs_5_0 and dxc cs_6_9 compiled only). A record holds what the pixel probe read and rebuilt at a
// pixel (its texels, position, SSAO, interpolated light and colour); the record count is a multiple of 64. W-L1
// (designs/d_r1639_1217.md 6.1): a record whose `kind` is not NO_KIND takes its falloff and lowdef from that bridge v38
// kind word at its model (kind_decode.hlsli), not from `linear_falloff` / `low_def`.
// TW_POINT_LIGHT_PARTS (R-2412): the light put together again from its two parts and the colours they leave out. PARTS_FAULT,
// the controls: 1 the colour divided out of the matte light instead of left out, 2 the matte light without its division by
// 1 - reflectance.
#include "./kind_decode.hlsli"

struct ProbeRecord {
  float4 channel_1;
  float4 channel_2;
  float4 channel_3;
  float4 position_ssao;
  float4 light;
  float4 colour_scale;  // w: the sun texture's texel 2 w
  float4 camera_position;
  uint model;
  uint linear_falloff;
  uint low_def;
  uint kind;  // NO_KIND: linear_falloff / low_def as given (W1)
};

static const uint NO_KIND = 0xFFFFFFFFu;

StructuredBuffer<ProbeRecord> records : register(t0);
RWStructuredBuffer<float4> lights : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const ProbeRecord record = records[id.x];
  TwPointLightSurface surface;
  surface.channel_1 = record.channel_1;
  surface.channel_2 = record.channel_2;
  surface.channel_3 = record.channel_3;
  surface.position = record.position_ssao.xyz;
  surface.model = record.model;
  const bool from_kind = record.kind != NO_KIND;
  const bool linear_falloff = from_kind ? KindLinear(record.kind) : (record.linear_falloff != 0u);
  const bool low_def = from_kind ? KindLowDef(record.kind, record.model, DECODE_DESIGN) : (record.low_def != 0u);
#if defined(TW_POINT_LIGHT_PARTS)
  float3 matte, shine;
  const float3 whole = TwPointLight(surface, record.light, record.colour_scale.rgb, linear_falloff, record.camera_position.xyz,
                                    record.colour_scale.w, 1.f, false, matte, shine);
  const float3 matte_colour = TwPointLightMatteColour(surface);
#if PARTS_FAULT == 1
  matte = (whole - shine) / matte_colour;
#elif PARTS_FAULT == 2
  if (surface.model == TW_POINT_LIGHT_SLM) matte *= 1.f - surface.channel_2.w;
#endif
  lights[id.x] = float4((matte * matte_colour + shine) * ((surface.model == TW_POINT_LIGHT_SLM) ? record.position_ssao.w : 1.f), 0.f);
#else
  lights[id.x] = float4(TwPointLight(surface, record.light, record.colour_scale.rgb, linear_falloff, record.camera_position.xyz,
                                     record.colour_scale.w, record.position_ssao.w, low_def),
                        0.f);
#endif
}
