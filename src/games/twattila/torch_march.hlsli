/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch and Fire Shadows "All" (screen_space_lights.hpp): the short shadow of a torch without lit bits, marched in its own light
// draw. Included behind the light shaders' cbuffers and gbuffer_channel_4_sampler (rt_local_lights.hlsli before).
// Copyright (c) 2023 Tomasz Stachowiak
// src: Tomasz Stachowiak, raymarch.hlsl (gist 9c8356bdaefbe80b1a22ae0aaee192db, 6bbc7183; Apache 2.0 or MIT), as Bevy 7d2000788
// crates/bevy_pbr/src/render/pbr_functions.wesl:294-329 calls it (contact_shadows.rs: 16 steps, .1 m thick). Changed: 1.6 m long, the
// most those two carry (raymarch.hlsl: thickness >= length / steps), and no farther than the light [NV: RTXDI RAB_VisibilityTest.hlsli:25];
// the noise not turned each frame (DLSS smears it); two steps of this depth's grain on the bias, whose own is a reversed depth's.
#ifndef SRC_GAMES_TWATTILA_TORCH_MARCH_HLSLI_
#define SRC_GAMES_TWATTILA_TORCH_MARCH_HLSLI_

// The light at `light_position`'s share reaching the pixel (SV_Position) by its march: 0 blocked, 1 reached, or no march asked for
// (rt_light_real.w 0) or the light out of range (its z).
float TorchShortShadow(float2 pixel, float3 light_position) {
  static const float LENGTH = 1.6f;     // metres
  static const float THICKNESS = 0.1f;  // metres
  static const float STEPS = 16.f;
  float visibility = 1.f;
  [branch]
  if (rt_light_real.w > 0.f && (rt_light_real.z <= 0.f || distance(light_position, camera_position) <= rt_light_real.z)) {
    // The view's part of the target, in texels.
    const float2 view_size = DrawRenderShare() * g_viewport_offset_scale.zw / g_screen_size.zw;
    const float2 view_first = g_viewport_offset_scale.xy / g_screen_size.zw;
    const float2 own = pixel + g_vpos_texel_offset;
    const float3 start = float3((((own - view_first) / view_size) * float2(2.f, -2.f)) + float2(-1.f, 1.f), gbuffer_channel_4_sampler.Load(int3(own, 0)).x);
    const float4 world = mul(float4(start, 1.f), inv_view_projection);
    const float3 to_light = light_position - (world.xyz / world.w);
    const float reach = min(LENGTH * rt_light_real.w, length(to_light));
    const float4 end = (float4(start, 1.f) * (projection._m32 / (start.z - projection._m22))) + mul(float4(normalize(to_light) * reach, 0.f), view_projection);
    // An end behind the camera: the way turned round.
    const float side = (end.w >= 0.f) ? 1.f : -1.f;
    float3 ray = ((end.xyz / (side * max(abs(end.w), 1e-10f))) - start) * side;
    const float3 edge = ((ray >= 0.f ? float3(1.f, 1.f, 1.f) : float3(-1.f, -1.f, 0.f)) - start) / ray;
    ray *= min(1.f, min(edge.x, min(edge.y, edge.z)));
    const float steps = max(2.f, min(STEPS, floor(length(ray.xy * 0.5f * view_size))));
    const float jitter = frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
    const float thickness = THICKNESS * rt_light_real.w;
    [loop]
    for (float step = 0.f; step < steps; ++step) {
      const float3 at = start + (ray * ((step + jitter) / steps));
      const float2 place = clamp((((at.xy * float2(0.5f, -0.5f)) + 0.5f) * view_size) + view_first, view_first + 0.5f, view_first + view_size - 0.5f) - 0.5f;
      const float2 part = frac(place);
      // The depth smoothed and at its nearest texel: only a ray behind both is in shadow. Texels (0, 1) (1, 1) (1, 0) (0, 0).
      const float4 four = gbuffer_channel_4_sampler.Gather(gbuffer_channel_4_sampler_s, (floor(place) + 1.f) * g_screen_size.zw);
      const float smoothed = lerp(lerp(four.w, four.z, part.x), lerp(four.x, four.y, part.x), part.y);
      const float nearest = (part.y < 0.5f) ? ((part.x < 0.5f) ? four.w : four.z) : ((part.x < 0.5f) ? four.x : four.y);
      const float2 scene = projection._m32 / (float2(smoothed, nearest) - projection._m22);
      const float ray_depth = projection._m32 / (at.z - projection._m22);
      const float farther = max(scene.x, scene.y);
      const float behind = ray_depth - min(scene.x, scene.y);
      const float grain = farther * farther * 1.1920929e-7f / abs(projection._m32);
      // Dark to half the thickness, then lighter.
      if ((farther * 1.000002f) + grain < ray_depth && behind < thickness) {
        visibility = saturate((behind / thickness * 2.f) - 1.f);
        break;
      }
    }
  }
  return visibility;
}

#endif  // SRC_GAMES_TWATTILA_TORCH_MARCH_HLSLI_
