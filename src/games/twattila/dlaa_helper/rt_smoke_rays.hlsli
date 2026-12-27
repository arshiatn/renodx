/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_RAYS_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_RAYS_HLSLI_

// The smoke's cards with the game's own picture, for every ray (rt_scene.hlsli includes this right before SmokeTransmittance, which
// takes the rays toward the sun). A card's words: ../smoke_words.hlsli.
#include "../smoke_words.hlsli"

static const uint SMOKE_BOXES = 0x04u;  // smoke_scene's third instance: a box a card (rt_smoke_boxes.cs_6_5.hlsl)

// Quad `quad` of a record of cards: the w of its two triangles' corners, wherever these are kept.
SmokeWords SmokeWordsAt(uint record_index, uint quad) {
  const uint3 first = TriangleUvs(record_index, quad * 2u);
  const uint3 second = TriangleUvs(record_index, quad * 2u + 1u);
  const uint words[6] = {first.x, first.y, first.z, second.x, second.y, second.z};
  return UnpackSmokeWords(words);
}

// The picture at `at` of its card (0 to 1, along its side and its height), as it is; a kind the game draws without one: 1. What it
// blocks: SmokeOpacity [the game's pixel shader vfx00 0xACE33D5D: opacity x mix(this cell, the next).a, cut to 1 by the blend]. For a
// ray toward the sun or a torch, its finest mip [NV: RTXDI fdbd9b3 RAB_RTShaders.hlsli:26 sampleGeometryMaterial(gs, 0, 0, 0, ...)].
// Not at hand: SmokeDisc, for an opacity of at most 1.
float4 SmokeTexel(SmokeWords smoke, float2 at) {
  if (smoke.picture == SMOKE_WHOLE) return 1.f;
  const HitTextureEntry picture = hit_texture_table[smoke.picture];
  if (picture.mips == 0u) return SmokeDisc(at) / max(smoke.opacity, 1.f);
  const float2 step = smoke.cell.zw * float2(at.x, 1.f - at.y);
  const Texture2D<float4> view = hit_texture_views[NonUniformResourceIndex(picture.descriptor)];
  return lerp(view.SampleLevel(mask_clamp, smoke.cell.xy + step, 0.f), view.SampleLevel(mask_clamp, smoke.next_cell + step, 0.f), smoke.mix);
}
float SmokeOpacity(SmokeWords smoke, float2 at) { return saturate(smoke.opacity * SmokeTexel(smoke, at).a); }
#if defined(SMOKE_LIT) || defined(SMOKE_FLAMES)
// The same for a ray that belongs to a pixel, `foot` wide in shares of the card's side and its height: the mip the graphics card picks
// for it [NV: RTX Remix a437ee8 resolve.slangh:1108-1121, utility/texture.slangh:35 SampleGrad]. A function of its own: the other rays'
// kernels keep their bytes.
float4 SmokeTexel(SmokeWords smoke, float2 at, float2 foot) {
  if (smoke.picture == SMOKE_WHOLE) return 1.f;
  const HitTextureEntry picture = hit_texture_table[smoke.picture];
  if (picture.mips == 0u) return SmokeDisc(at) / max(smoke.opacity, 1.f);
  const float2 step = smoke.cell.zw * float2(at.x, 1.f - at.y);
  const float2 foot_x = float2(foot.x * smoke.cell.z, 0.f);
  const float2 foot_y = float2(0.f, foot.y * smoke.cell.w);
  const Texture2D<float4> view = hit_texture_views[NonUniformResourceIndex(picture.descriptor)];
  return lerp(view.SampleGrad(mask_clamp, smoke.cell.xy + step, foot_x, foot_y), view.SampleGrad(mask_clamp, smoke.next_cell + step, foot_x, foot_y), smoke.mix);
}
float SmokeWidth();  // rt_camera.hlsli, whose constants are declared after this file
#endif

// The share of a soft sphere's chord ahead of the ray's start, `along` metres to its middle, `across` 0 to 1 from it (no
// straight edge where a card meets the ground).
float SmokeAhead(float along, float radius, float across) {
  const float half_chord = radius * sqrt(max(1.f - across * across, 1e-4f));
  return saturate((along + half_chord) / (2.f * half_chord));
}

#if defined(SMOKE_READ)
void TriangleCorners(uint record_index, uint primitive, out float3 v0, out float3 v1, out float3 v2);  // rt_scene.hlsli, below

// Quad `quad` of a smoke record, whichever words it has. Today's discs (RECORD_SMOKE_CARDS not set): two halves, 1 + opacity and radius;
// white, for the plays of old takes alone (RENODX_TW_TEST_SMOKE_BOXES).
SmokeWords SmokeWordsOf(uint record_index, uint quad) {
  if (((records[record_index].z >> 16) & RECORD_SMOKE_CARDS) != 0u) return SmokeWordsAt(record_index, quad);
  const float2 scale = abs(UnpackUv(TriangleUvs(record_index, quad * 2u).x));
  SmokeWords smoke = (SmokeWords)0;
  smoke.opacity = scale.x - 1.f;
  smoke.radius = scale.y;
  smoke.pivot = 0.5f;
  smoke.colour = 1.f;
  smoke.sun = 0.0795774683f;
  return smoke;
}

struct SmokeQuad {
  float3 middle;
  float3 side;  // halves
  float3 up;
};

// Quad `quad` of record `record_index` from its corners (rt_smoke's order), back from its place a radius toward the sun.
SmokeQuad SmokeQuadAt(uint record_index, uint quad, SmokeWords smoke, float3 toward_sun) {
  float3 low, right, high;
  TriangleCorners(record_index, quad * 2u, low, right, high);
  SmokeQuad card;
  card.middle = (low + high) * 0.5f - toward_sun * smoke.radius;
  card.side = (right - low) * 0.5f;
  card.up = (high - right) * 0.5f;
  if (((records[record_index].z >> 16) & RECORD_SMOKE_CARDS) == 0u) {
    // rt_scene_data drew a disc's square in to where it gives shade (SmokeReach).
    card.side *= smoke.radius / max(length(card.side), 1e-6f);
    card.up *= smoke.radius / max(length(card.up), 1e-6f);
  }
  return card;
}

// From a particle's place to its card's middle.
float3 SmokeToMiddle(SmokeQuad card, float2 pivot) {
  return card.side * (1.f - 2.f * pivot.x) + card.up * (1.f - 2.f * pivot.y);
}

// Along any ray but the sun's: the cards as boxes, each turned to `viewer` as the ray meets it [NV: RTX Remix a437ee8
// resolve.slangh:1021-1068: a sprite turns to the viewer, a beam round its axis across the ray]. Remix turns a sprite by the
// shortest way from the eye's facing, whose up is up; ours face the sun, from which that way tips a flame over: the turn is
// from the sun's right and up to this viewer's, as the game's own geometry shader builds the card (../smoke_card.hlsli), round
// the particle's place [a box a sprite: rtx_accel_manager.cpp:1845-1925]. `viewer`: a torch's point (the light as the camera), or the
// camera unfolded behind the ray's start (Remix's virtualCamera: origin - direction x the metres the path already has).
// The caller asks whether this frame has boxes (rt_di_surface.hlsli DI_SMOKE, rt_camera.hlsli smoke_store): `flags` SMOKE_MET speaks
// of the sun's rays alone.
#if defined(SMOKE_LIT)
// With the smoke's own light toward the ray's start added to `smoke_light`: four places by distance; a fifth card puts the
// nearest one into the sum [NV: Remix resolve.slangh:816-840, :997, :1206-1227, :1262-1284, her form with rtx.wboitEnabled off;
// her default (:1198-1205, :1248-1260) knows no order and loses about 46 % of thin smoke's light]. A pass that defines SMOKE_LIT
// before rt_scene.hlsli brings SmokeLit: what a card `along` metres down the ray sends to its start, through the fog between, over
// what lies behind it. `base`: its picture's first colour, already weighed by its opacity, as the game splits them
// [vfx00 0xACE33D5D: light x min(rgb, a) + glow x (rgb - a)]: it takes the scene's light. `density`: what the card blocks, for the
// fog's own light before it. `glowing`: the second colour (the glow in it), which shines by itself, also where the picture blocks
// nothing. `flames`: how much of that and of the flames this ray shows (rt_path.hlsli ReflectPixel); 0: a flame is not there, as for a
// torch's ray.
float3 SmokeLit(float3 origin, float3 direction, float along, SmokeWords smoke, float3 base, float3 glowing, float density);
float SmokeAlong(float3 origin, float3 direction, float range, float3 viewer, inout float3 smoke_light, float flames = 0.f) {
  float4 waiting[4] = {float4(0.f, 0.f, 0.f, 1.f), float4(0.f, 0.f, 0.f, 1.f), float4(0.f, 0.f, 0.f, 1.f), float4(0.f, 0.f, 0.f, 1.f)};
  float4 waiting_at = -3.0e38f;  // empty places go first
  float left = 1.f;
#else
// `faint`, `chance`: SmokeTransmittance's roulette.
#if defined(SMOKE_FLAMES)  // ReSTIR PT's last pass: the shine of a path it shows meets flames too, `flames` as above
float SmokeAlong(float3 origin, float3 direction, float range, float3 viewer, float faint = 0.f, float chance = 0.f, float flames = 0.f) {
#else
float SmokeAlong(float3 origin, float3 direction, float range, float3 viewer, float faint = 0.f, float chance = 0.f) {
#endif
  const float dark = max(SMOKE_OPAQUE, faint * chance);
#endif
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_SKIP_TRIANGLES) query;
  query.TraceRayInline(smoke_scene, RAY_FLAG_NONE, SMOKE_BOXES, ray);
  const float3 toward_sun = normalize(sun[uint2(0, 0)].xyz);
  const float3 sun_right = SmokeRight(toward_sun);
  const float3 sun_up = cross(sun_right, toward_sun);
  float transmittance = 1.f;
  while (query.Proceed()) {
    const uint record_index = query.CandidateInstanceID() + query.CandidateGeometryIndex();
    const uint quad = query.CandidatePrimitiveIndex();
    // The quads' corners are the world's, the ray may start from the eye (rt_d3d12.hpp eye_): the instance's rows say.
    const float3 start = query.CandidateObjectRayOrigin();
    const SmokeWords smoke = SmokeWordsOf(record_index, quad);
#if defined(SMOKE_LIT) || defined(SMOKE_FLAMES)
    // Its torch lights the scene already: neither light nor shade of it in the Light Bounce and in rough reflections [NV: RTX Remix's
    // default, enableUnorderedEmissiveParticlesInIndirectRays false: rtx_options.h:862-866, integrator_indirect.slangh:263-264; Quake II RTX
    // f2526e9 indirect_lighting.rgen:237-244].
    const bool flame = smoke.own_light > SMOKE_FLAME;
    if (flame && flames <= 0.f) continue;
#else
    // A torch's ray: a flame is the light itself and takes nothing from it, or a big fire would lose half of its own [NV: RTXDI ends the
    // ray before its emitter; RTX Remix a437ee8 visibility.slangh:405: no particle casts a shadow, and rtx_instance_manager.cpp:1488-1494
    // keeps those that shine apart from the rest]. The smoke round it does dim it.
    if (smoke.own_light > SMOKE_FLAME) continue;
#endif
    SmokeQuad card = SmokeQuadAt(record_index, quad, smoke, toward_sun);
    const float3 centre = card.middle - SmokeToMiddle(card, smoke.pivot);
    const float3 to = normalize(centre - (viewer + (start - origin)));
    if (smoke.kind == 0u) {
      const float3 right = SmokeRight(-to);
      const float3 up = cross(right, -to);
      const float3 side = right * dot(card.side, sun_right) + up * dot(card.side, sun_up);
      const float3 height = right * dot(card.up, sun_right) + up * dot(card.up, sun_up);
      // Their lengths stay (an upright card that is turned as well does not lie across the sun).
      card.side = side * (length(card.side) * rsqrt(max(dot(side, side), 1e-12f)));
      card.up = height * (length(card.up) * rsqrt(max(dot(height, height), 1e-12f)));
    } else if (smoke.kind == 1u) {
      const float3 across = cross(card.up, (dot(direction, to) < 0.f) ? -direction : direction);
      card.side = across * (length(card.side) * rsqrt(max(dot(across, across), 1e-12f)));
    }
    if (smoke.kind != 2u) card.middle = centre + SmokeToMiddle(card, smoke.pivot);
    const float3 normal = cross(card.side, card.up);
    const float slope = dot(normal, direction);
    if (slope == 0.f) continue;
    const float along = dot(card.middle - start, normal) / slope;
    const float3 offset = start + direction * along - card.middle;
    const float2 squares = float2(dot(card.side, card.side), dot(card.up, card.up));
    // Both at once: a card along its velocity that is turned as well leans in the game (its sides are not square to each other).
    const float leaning = dot(card.side, card.up);
    const float2 shares = float2(dot(offset, card.side), dot(offset, card.up));
    const float2 at = (shares * squares.yx - shares.yx * leaning) / (squares.x * squares.y - leaning * leaning);
    // Not a number (a card right on its viewer) is a miss too.
    if (!(along < range && all(abs(at) < 1.f)) || along <= -smoke.radius) continue;
#if defined(SMOKE_LIT) || defined(SMOKE_FLAMES)
    // The pixel's cone, from the camera over the mirror or the surface to the card, over the card's width and height; the card's slope left out
    // [NV: Remix resolve.slangh:1108-1110; geometry_resolver.slangh:3207-3211; integrator_indirect.slangh:255-260].
    const float4 texel = SmokeTexel(smoke, at * 0.5f + 0.5f, SmokeWidth() * (distance(viewer, origin) + along) * 0.5f * rsqrt(squares));
#else
    const float4 texel = SmokeTexel(smoke, at * 0.5f + 0.5f);
#endif
    // Its last twentieth of the way a card fades out, so that none cuts the ray's end [NV: Remix resolve.slangh:1183,
    // rtx_options.h:946 particleSoftnessFactor 0.05].
    float shown = SmokeAhead(along, smoke.radius, length(at)) * saturate((range - along) / (range * 0.05f));
#if defined(SMOKE_LIT) || defined(SMOKE_FLAMES)
    if (flame) {
      shown *= flames;
    }
#endif
    const float density = saturate(smoke.opacity * texel.a) * shown;
    transmittance *= 1.f - density;
#if defined(CONTROL_SMOKE_TWICE)  // tests only: a particle met twice
    transmittance *= 1.f - density;
#endif
#if defined(SMOKE_LIT)
    const float nearest = min(min(waiting_at.x, waiting_at.y), min(waiting_at.z, waiting_at.w));
    const uint place = (waiting_at.x == nearest) ? 0u : (waiting_at.y == nearest) ? 1u : (waiting_at.z == nearest) ? 2u : 3u;
    smoke_light += waiting[place].rgb * left;
    const float3 weighed = smoke.colour * (smoke.opacity * shown);
    // A flame's `weighed` has its share already.
    const float3 glowing = saturate(texel.rgb - texel.a) * weighed * (smoke.glow * (flame ? 1.f : flames));
    left *= waiting[place].a;
    waiting[place] = float4(SmokeLit(origin, direction, along, smoke, min(texel.rgb, texel.a) * weighed, glowing, density), 1.f - density);
    waiting_at[place] = along;
#else
    if (transmittance <= dark) return 0.f;
#endif
  }
#if defined(SMOKE_LIT)
  [unroll]
  for (uint last = 0u; last < 4u; ++last) {
    const float nearest = min(min(waiting_at.x, waiting_at.y), min(waiting_at.z, waiting_at.w));
    const uint place = (waiting_at.x == nearest) ? 0u : (waiting_at.y == nearest) ? 1u : (waiting_at.z == nearest) ? 2u : 3u;
    smoke_light += waiting[place].rgb * left;
    left *= waiting[place].a;
    waiting[place] = float4(0.f, 0.f, 0.f, 1.f);
    waiting_at[place] = 3.0e38f;
  }
  return transmittance;
#else
  return max(transmittance, faint);
#endif
}
#endif  // SMOKE_READ

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SMOKE_RAYS_HLSLI_
