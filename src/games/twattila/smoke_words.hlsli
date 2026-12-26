/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SMOKE_WORDS_HLSLI_
#define SRC_GAMES_TWATTILA_SMOKE_WORDS_HLSLI_

// A smoke quad's picture in the w of its six corners (rt_smoke writes them, the helper reads them with rt_scene.hlsli TriangleUvs): no buffer
// grows. Each word crosses an RGBA32F texture, so its upper half is always a half from 0.5 to 3: never a denormal, never a NaN.
// 0, 1: the corner of the cell and of the next one (exact to 1 / 1024: a texel of the game's pictures), x whole in ten bits, 1 + y;
//       in the six bits left the sun's share (2^((step - 63) / 10)) and the light the particle has of its own (0: none, else
//       2^((step - 32) / 4))
// 2: 1 + the cell's size | 3: half the soft sphere's chord in metres, 1 + opacity
// 4: the picture's id (hit_textures.h; 0: not at hand, a disc; SMOKE_WHOLE: the game draws none, the card whole), 1 + the cells' mix
//    in 32 steps and the glow in 32 (0: none, else 2^((step - 11) / 3))
// 5: the kind in two bits and the colour in 4, 5 and 5, 1 + the pivot in 30 steps each way

// The axis to the right across `toward` a viewer, level as the game's camera's; its up is cross(right, toward).
float3 SmokeRight(float3 toward)
{
  return normalize(cross(toward, (abs(toward.y) < 0.9901112f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f)));
}

// Where the game's picture is not at hand (the first frames; a game whose stream does not hold it): a round disc that carries
// the pictures' mean opacity and profile, `at` 0 to 1 across the card [OURS OP-228: fitted to four of the game's pictures; the light
// left on three battle frames is within 0.023 of the pictures' own, a disc of full opacity is 0.27 to 0.31 too dark].
float SmokeDisc(float2 at)
{
  return 0.7f * (1.f - smoothstep(0.f, 0.75f, length(at * 2.f - 1.f)));
}

// A card whose own light is stronger is a flame, a spark or lightning, not smoke. The game's `emissive`, in the running game's table as in
// its files: 0 to 0.9 in its smoke and dust, 2 in a sand storm, 15 to 90 in its fires.
static const float SMOKE_FLAME = 4.f;  // [OURS OP-457: a gap in the game's own numbers; its fires share the smoke's blend]
static const uint SMOKE_WHOLE = 0xFFFFu;  // no hit texture's id (hit_textures.h HIT_TEXTURE_COUNT)

struct SmokeWords
{
  float4 cell;
  float2 next_cell;
  float mix;
  float opacity;
  float radius;
  uint picture;
  uint kind;
  float2 pivot;
  float glow;
  float3 colour;
  float sun;       // the share of the sun's colour that lights it, its mean over all sides
  float own_light;  // the game's ps_lighting_legacy_params.z: light in the place of the scene's, all of it from 1 on
};

// The bits of the half nearest to `value`, 0.0001 to 65000. Not f32tof16: the graphics card cuts off what a half does not hold, and a card
// stood up to a thousandth of its radius off its place, always toward the same side. [OURS OP-429, as dlaa_helper/rt_scene.hlsli NearestHalf:
// NVIDIA's packing takes the plain conversion, RTXPT Packing.hlsli:222-237]
uint HalfBits(float value)
{
  return (asuint(value) + 0x1000u - 0x38000000u) >> 13u;
}

void PackSmokeWords(SmokeWords smoke, out uint words[6])
{
  const uint sun = (uint)clamp(round(log2(max(smoke.sun, 1e-3f)) * 10.f + 63.f), 0.f, 63.f);
  const uint own_light = (smoke.own_light > 0.f) ? (uint)clamp(round(log2(smoke.own_light) * 4.f + 32.f), 1.f, 63.f) : 0u;
  words[0] = min((uint)round(smoke.cell.x * 1024.f), 1023u) | (sun << 10u) | (HalfBits(1.f + smoke.cell.y) << 16u);
  words[1] = min((uint)round(smoke.next_cell.x * 1024.f), 1023u) | (own_light << 10u) | (HalfBits(1.f + smoke.next_cell.y) << 16u);
  words[2] = HalfBits(1.f + smoke.cell.z) | (HalfBits(1.f + smoke.cell.w) << 16u);
  words[3] = HalfBits(smoke.radius) | (HalfBits(1.f + min(smoke.opacity, 2.f)) << 16u);
  const uint glow = (smoke.glow > 0.f) ? (uint)clamp(round(log2(smoke.glow) * 3.f + 11.f), 1.f, 31.f) : 0u;
  words[4] = (smoke.picture & 0xFFFFu) | ((0x3C00u | ((uint)round(saturate(smoke.mix) * 31.f) << 5u) | glow) << 16u);
  const uint3 colour = (uint3)round(saturate(smoke.colour) * float3(15.f, 31.f, 31.f));
  words[5] = smoke.kind | (colour.r << 2u) | (colour.g << 6u) | (colour.b << 11u)
             | ((0x3C00u | ((uint)round(saturate(smoke.pivot.x) * 30.f) << 5u) | (uint)round(saturate(smoke.pivot.y) * 30.f)) << 16u);
}

SmokeWords UnpackSmokeWords(uint words[6])
{
  SmokeWords smoke;
  smoke.cell = float4(float(words[0] & 1023u) / 1024.f, f16tof32(uint3(words[0] >> 16u, words[2], words[2] >> 16u)) - 1.f);
  smoke.next_cell = float2(float(words[1] & 1023u) / 1024.f, f16tof32(words[1] >> 16u) - 1.f);
  smoke.sun = exp2((float((words[0] >> 10u) & 63u) - 63.f) / 10.f);
  const uint own_light = (words[1] >> 10u) & 63u;
  smoke.own_light = (own_light == 0u) ? 0.f : exp2((float(own_light) - 32.f) / 4.f);
  smoke.radius = f16tof32(words[3]);
  smoke.opacity = f16tof32(words[3] >> 16u) - 1.f;
  smoke.picture = words[4] & 0xFFFFu;
  smoke.mix = float((words[4] >> 21u) & 31u) / 31.f;
  const uint glow = (words[4] >> 16u) & 31u;
  smoke.glow = (glow == 0u) ? 0.f : exp2((float(glow) - 11.f) / 3.f);
  smoke.kind = words[5] & 3u;
  smoke.pivot = float2((words[5] >> 21u) & 31u, (words[5] >> 16u) & 31u) / 30.f;
  smoke.colour = float3((words[5] >> 2u) & 15u, (words[5] >> 6u) & 31u, (words[5] >> 11u) & 31u) / float3(15.f, 31.f, 31.f);
  return smoke;
}

#endif  // SRC_GAMES_TWATTILA_SMOKE_WORDS_HLSLI_
