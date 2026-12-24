/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of the game's banner shader 0xB6E1E42E (UnitBanner): drawn again in the viewport the jitter moved (dlaa.hpp
// JitterViewport: its camera is its own, without the jitter). The place now in the game's steps; the place before by last
// frame's banner (motion_banner_match.cs), its matrix and its cloth as the game had written it then.
#include "./motion_common.hlsli"
#include "./motion_banner.hlsli"

cbuffer GameBanner : register(b0)
{
  float4 g_camera_rows[4];
};
StructuredBuffer<BannerMatrix> t_banners : register(t0);
Buffer<uint> t_matches : register(t23);  // 1 + last frame's banner (0: none)
StructuredBuffer<BannerMatrix> t_last_banners : register(t26);
StructuredBuffer<BannerInfo> t_last_infos : register(t27);
ByteAddressBuffer t_last_cloth : register(t28);

struct BannerVertex {
  float3 position : POSITION;
  float2 normal : NORMAL;
  float2 texcoord : TEXCOORD;
  uint instance : SV_InstanceID;
  uint vertex : SV_VertexID;
};

precise float4 Placed(float3 position, BannerMatrix banner)
{
  precise float4 local = float4(position, 1.f);
  precise float4 place;
  place.x = dot(float4(banner.rows[0].x, banner.rows[1].x, banner.rows[2].x, banner.rows[3].x), local);
  place.y = dot(float4(banner.rows[0].y, banner.rows[1].y, banner.rows[2].y, banner.rows[3].y), local);
  place.z = dot(float4(banner.rows[0].z, banner.rows[1].z, banner.rows[2].z, banner.rows[3].z), local);
  place.w = dot(float4(banner.rows[0].w, banner.rows[1].w, banner.rows[2].w, banner.rows[3].w), local);
  return place;
}

MotionVertex main(BannerVertex vertex)
{
  precise float4 place = Placed(vertex.position, t_banners[vertex.instance]);
  precise float4 position = Clip(place, g_camera_rows[0], g_camera_rows[1], g_camera_rows[2], g_camera_rows[3]);
  precise float4 last_place = place;
  const uint match = (g_has_last != 0u) ? t_matches[vertex.instance + g_first_row] : 0u;
  if (match != 0u) {
    const BannerInfo last = t_last_infos[match - 1u];
    const float3 cloth = (vertex.vertex < last.cloth_count)
                             ? asfloat(t_last_cloth.Load3(last.cloth + vertex.vertex * last.cloth_stride))
                             : vertex.position;
    last_place = Placed(cloth, t_last_banners[match - 1u]);
  }
  return MotionOut(position, place, last_place);
}
