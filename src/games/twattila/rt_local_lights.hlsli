/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray-traced local light shadows in the games' light passes (rt_core.hpp BindLocalLights; the helper's rt_trace traces
// them at the render pixels): t42 the lit bits of this frame's traced lights, b9 their world positions and count (b12 is
// the render scale's: render_scale.hlsli), t60 the place table of the whole list (RT_LIGHT_LIST).
// Up to 128 lights (bridge v31): each 8 x 8 tile of t42 traces its own 32 (its list in t42's rows from b9's z down: tile (x, y)'s 8 words at column x * 4 + (word & 3), row z + y * 2 + (word >> 2),
// a light's index a byte each in the list's order, 0xFF past its end) and the pixel's bits are the list's order. z 0
// (screen-space torch shadows): the bits are the first 32 lights' own. A light not traced at the pixel, or nothing
// bound, stays as the game draws it.
#ifndef SRC_GAMES_TWATTILA_RT_LOCAL_LIGHTS_HLSLI_
#define SRC_GAMES_TWATTILA_RT_LOCAL_LIGHTS_HLSLI_

#include "./rt_light_match.h"

Texture2D<uint> t_rt_light_mask : register(t42);
cbuffer rt_local_lights : register(b9) {
  float4 rt_light_positions[128];  // xyz, w the reach (metres)
  uint4 rt_light_count;            // x; y the glow (asfloat: torch and fire light in fog and smoke, 0 none); z the tiles' row; w RT_LIGHT_WORDS_*
  float4 rt_light_colours[128];    // rgb; w 1: the light falls off linearly (its shader's), 0 squared
#if defined(RT_LIGHT_REAL_FORM)
  float4 rt_light_real;            // x the real torches' brightness, y their radius (as the positions); only with RT_LIGHT_WORDS_REAL;
                                   // z the short torch shadows' range (as the positions, 0 any), w their units a metre, 0 none (torch_march.hlsli)
#endif
};

// b9's w, bits: what this frame's mask words are. RATIO: each pixel's shadow ratio (bridge RT_LIGHT_RATIO). DI: the frame
// asked Path-Traced Torch Light (bridge RT_DI_LIGHTS): the word 0 marks a pixel whose listed lights the helper's DI lights
// (elsewhere at most 4 of its list's lights reach a pixel, so without RATIO no other word is 0).
static const uint RT_LIGHT_WORDS_RATIO = 1u;
static const uint RT_LIGHT_WORDS_DI = 2u;
#if defined(RT_LIGHT_LIST)
// The frame asked for a picker over the whole list of torches (Torch and Fire Lights "All"; Attila's light shaders alone
// define RT_LIGHT_LIST). The helper's answer is in the mask: RT_LIGHT_LIST_MARKER at the tile lists' first
// texel; without it (it fell back) the frame's words are the other two bits'.
static const uint RT_LIGHT_WORDS_ALL = 4u;
#include "./rt_light_table.h"
ByteAddressBuffer t_rt_light_table : register(t60);
#endif
// Attila's eight light shaders without the game's point shadow maps define RT_LIGHT_SHORT_SHADOW (with RT_LIGHT_REAL_FORM): the only ones
// whose draws take the screen's torch shadows (rt_scene.hpp OnPointLightDraw).
#if defined(RT_LIGHT_REAL_FORM)
// The frame's torches are real lights (Torch Light "Real", dlaa_bridge.h RT_LIGHT_REAL), whatever else is bound. Attila's 40 light
// shaders define RT_LIGHT_REAL_FORM.
static const uint RT_LIGHT_WORDS_REAL = 8u;
// Beside it: their shine by NVIDIA's GGX (tw_point_light.hlsli TwPointLightNvidiaShine), as the helper's; without it the game's lobe.
static const uint RT_LIGHT_WORDS_SHINE = 16u;
#include "./torch_falloff.hlsli"
#define TW_POINT_LIGHT_NVIDIA_SHINE 1
#include "./tw_point_light.hlsli"

// What a light shader of the game draws of a real torch, for a pixel or a torch the helper does not light: the game's `matte` and
// `shine` before its falloff (the torch's colour and the diffuse scale in both; with RT_LIGHT_WORDS_SHINE `surface`'s own, whose matte
// light has no part of the game's shine taken out), RTX Remix's light on them, each lobe with its limit,
// and Donut's window (1 - (d / r)^4)^2 [NV: Donut include/donut/shaders/lighting.hlsli:104-106]: the game draws each torch as a volume
// that ends at the reach, where Remix's endless light would be cut.
// `light`: the torch's place, w its reach; `colour`: its own, with the diffuse scale.
float3 RtRealLight(TwPointLightSurface surface, float3 camera_place, float3 matte, float3 shine, bool linear_falloff, float light_distance,
                   float4 light, float3 colour) {
  if (!TorchGivesLight(colour * rt_light_real.x)) return 0.f;
  if ((rt_light_count.w & RT_LIGHT_WORDS_SHINE) != 0u) {
    // The scale 1: `colour` holds the frame's. No falloff yet. The lamp's tangent: [NV: Donut lighting.hlsli:123-125].
    TwPointLightAlong(surface, (surface.position - light.xyz) / max(light_distance, 1e-3f), 1.f, colour, camera_place, 1.f, 1.f, false, true,
                      min(rt_light_real.y / max(light_distance, 1e-3f), 1.f), matte, shine);
    matte *= TwPointLightMatteColour(surface);
  }
  const float share = light_distance / light.w;
  const float window = saturate(1.f - (share * share * share * share));
  const float falloff = TorchFalloff(linear_falloff, light_distance, light.w) * window * window * rt_light_real.x;
  return TorchSampleKept(matte * falloff) + TorchSampleKept(shine * falloff);
}
#endif

// The local lights' light reaching a world point (no shadows): each one's colour times its shader's falloff (smooth
// (1 - distance / reach)^2 or linear 1 - distance / reach), times the glow setting. Torches and fires lighting the smoke
// and dust near them (vfx00): the 32 brightest.
float3 RtLocalLightAt(float3 world) {
  float3 light = 0.f;
  [loop]
  for (uint index = 0u; index < min(rt_light_count.x, 32u); ++index) {
    const float falloff = saturate(1.f - (distance(rt_light_positions[index].xyz, world) / max(rt_light_positions[index].w, 1.0002184e-3f)));
    light += rt_light_colours[index].rgb * ((rt_light_colours[index].w != 0.f) ? falloff : (falloff * falloff));
  }
  return light * asfloat(rt_light_count.y);
}

// Whether the rays trace the light at `light_position` at a render pixel (nothing bound: no; the traced light nearest it
// within RT_LIGHT_MATCH_DISTANCE stands for it: the traced positions are a few frames old), and then its share reaching
// it (`visibility`: 0 blocked, 1 reached; 1 when not traced). A light pass whose draws hold lights the rays may not trace
// keeps the game's shadow map for those, per pixel, by it.
bool RtLocalLightTraced(int2 render_pixel, float3 light_position, out float visibility) {
  visibility = 1.f;
  uint width, height;
  t_rt_light_mask.GetDimensions(width, height);
  if (width == 0u) return false;
  const uint count = min(rt_light_count.x, 128u);
  const uint tile_row = rt_light_count.z;
  const int2 tile = render_pixel >> 3;
  uint nearest = 32u;
  float nearest_distance = RT_LIGHT_MATCH_DISTANCE * RT_LIGHT_MATCH_DISTANCE;
  uint word = 0u;
  [loop]
  for (uint slot = 0u; slot < 32u; ++slot) {
    if (tile_row != 0u && (slot & 3u) == 0u) {
      word = t_rt_light_mask.Load(int3((tile.x * 4) + int((slot >> 2) & 3u), int(tile_row) + (tile.y * 2) + int(slot >> 4), 0));
    }
    const uint light = (tile_row != 0u) ? ((word >> ((slot & 3u) * 8u)) & 0xFFu) : slot;
    if (light >= count) break;
    const float3 offset = rt_light_positions[light].xyz - light_position;
    if (dot(offset, offset) < nearest_distance) {
      nearest_distance = dot(offset, offset);
      nearest = slot;
    }
  }
  if (nearest >= 32u) return false;
  const uint pixel_word = t_rt_light_mask.Load(int3(render_pixel, 0));
  // b9's w 1 (Torch and Fire Shadows from the Light Bounce, bridge RT_LIGHT_RATIO): the word is the pixel's shadow ratio
  // (a float 0-1, the same for all its lights), or with its top bit set its own bits (RT_SCENE_LIGHT_BITS: a corner, crack
  // or edge the ratio can't serve, traced; the list's light 31 reads that bit, lit); else its bits.
  visibility = (rt_light_count.w != 0u && pixel_word < 0x80000000u) ? saturate(asfloat(pixel_word)) : (float)((pixel_word >> nearest) & 1u);
  return true;
}

// The light at `light_position`'s share reaching a render pixel: 0 blocked, 1 reached (or not traced).
float RtLocalLightVisibility(int2 render_pixel, float3 light_position) {
  float visibility;
  RtLocalLightTraced(render_pixel, light_position, visibility);
  return visibility;
}

// The two above for a light known by its place and its reach (`light`: xyz, w metres; Attila's light shaders): most of
// Attila's torches are two lights at one place, a near bright one and a far dim one, often only one of them listed.
// A light whose own record the pixel's list lacks stays as the game draws it in a DI pixel (the helper's DI lights the
// listed ones alone); elsewhere it takes the bit of a listed light at its place: the same point's shadow. A burning house's
// lights have nearly the same reach too: the pick lists them together or not at all (light_stacks.hpp).
bool RtLocalLightTraced(int2 render_pixel, float4 light, out float visibility) {
  visibility = 1.f;
  uint width, height;
  t_rt_light_mask.GetDimensions(width, height);
  if (width == 0u) return false;
  const uint count = min(rt_light_count.x, 128u);
  const uint tile_row = rt_light_count.z;
  const int2 tile = render_pixel >> 3;
#if defined(RT_LIGHT_LIST)
  if ((rt_light_count.w & RT_LIGHT_WORDS_ALL) != 0u && tile_row != 0u && t_rt_light_mask.Load(int3(0, tile_row, 0)) == RT_LIGHT_LIST_MARKER) {
    // The word 0: the picker lights this pixel, with every torch of its list. Elsewhere, and for a torch the list does not hold yet
    // (the records are 3 to 4 frames old), the game's own light and shadow stay.
    if (t_rt_light_mask.Load(int3(render_pixel, 0)) != 0u) return false;
    const int3 cell = int3(floor(light.xyz));
    const uint bucket = t_rt_light_table.Load(RT_LIGHT_TABLE_HEADER_BYTES + (RtLightTableBucket(cell.x, cell.y, cell.z) * 4u));
    const uint first_entry = RT_LIGHT_TABLE_HEADER_BYTES + ((RT_LIGHT_TABLE_BUCKETS + (bucket & RT_LIGHT_TABLE_FIRST_MASK)) * 4u);
    const uint first_light = t_rt_light_table.Load(0u);
    // By the place alone [NV: RTX Remix a437ee8 rtx_light_manager.cpp:568-597: a sphere light is the same one by its place, no radius
    // asked]: this list holds every light of a place, and a fire's reach can halve or double in the records' frames (the campaign
    // map's fires, log of 12-23): asked for it too, the fire was lit by the picker and by the game at once, unshadowed.
    [loop]
    for (uint entry = 0u; entry < (bucket >> RT_LIGHT_TABLE_COUNT_SHIFT); ++entry) {
      const float3 offset = asfloat(t_rt_light_table.Load3(first_light + (t_rt_light_table.Load(first_entry + (entry * 4u)) * 16u))) - light.xyz;
      if (dot(offset, offset) < RT_LIGHT_MATCH_DISTANCE * RT_LIGHT_MATCH_DISTANCE) {
        visibility = 0.f;
        return true;
      }
    }
    return false;
  }
  const uint words = rt_light_count.w & (RT_LIGHT_WORDS_RATIO | RT_LIGHT_WORDS_DI);
#else
  const uint words = rt_light_count.w;
#endif
  uint own = 32u;
  uint placed = 32u;  // the nearest of any reach
  float own_distance = RT_LIGHT_MATCH_DISTANCE * RT_LIGHT_MATCH_DISTANCE;
  float placed_distance = own_distance;
  uint word = 0u;
  [loop]
  for (uint slot = 0u; slot < 32u; ++slot) {
    if (tile_row != 0u && (slot & 3u) == 0u) {
      word = t_rt_light_mask.Load(int3((tile.x * 4) + int((slot >> 2) & 3u), int(tile_row) + (tile.y * 2) + int(slot >> 4), 0));
    }
    const uint index = (tile_row != 0u) ? ((word >> ((slot & 3u) * 8u)) & 0xFFu) : slot;
    if (index >= count) break;
#if defined(RT_LIGHT_SHORT_SHADOW)
    // Listed but not marched (sss_lights: past its budget): it has no bits, its own draw makes its shadow.
    if (rt_light_real.w > 0.f && rt_light_colours[index].w != 0.f) continue;
#endif
    const float4 listed = rt_light_positions[index];
    const float3 offset = listed.xyz - light.xyz;
    const float distance_squared = dot(offset, offset);
    if (distance_squared < placed_distance) {
      placed_distance = distance_squared;
      placed = slot;
    }
    if (distance_squared < own_distance && abs(listed.w - light.w) <= RT_LIGHT_MATCH_REACH * max(listed.w, light.w)) {
      own_distance = distance_squared;
      own = slot;
    }
  }
  if (placed >= 32u) return false;
  const uint pixel_word = t_rt_light_mask.Load(int3(render_pixel, 0));
  if (own >= 32u) {
    // With RATIO too, the word 0 may be the ratio 0: the light at its place decides, as in every other pixel (the pick then
    // lists every light at one place or none, so none goes dark by it).
    if (words == RT_LIGHT_WORDS_DI && pixel_word == 0u) return false;
    own = placed;
  }
  visibility = ((rt_light_count.w & RT_LIGHT_WORDS_RATIO) != 0u && pixel_word < 0x80000000u) ? saturate(asfloat(pixel_word))
                                                                                             : (float)((pixel_word >> own) & 1u);
  return true;
}

float RtLocalLightVisibility(int2 render_pixel, float4 light) {
  float visibility;
  RtLocalLightTraced(render_pixel, light, visibility);
  return visibility;
}

// The ambient occlusion `ssao` a light shader multiplies its light by: left out (1) in a frame that asked Path-Traced
// Torch Light, whose DI pixels take none (rt_di_composite), so no edge shows between the two kinds of pixel.
// src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/CompositingPass.hlsl:100 direct light without ambient occlusion.
float RtLocalLightOcclusion(float ssao) {
  return ((rt_light_count.w & RT_LIGHT_WORDS_DI) != 0u) ? 1.f : ssao;
}

#endif  // SRC_GAMES_TWATTILA_RT_LOCAL_LIGHTS_HLSLI_
