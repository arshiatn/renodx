/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sky as a ray from a surface brings it (one text for the paths, rt_path.hlsli, and for the direct light's memory,
// rt_di_surface.hlsli): the game's ambient cube or the sky's map (rt_env.hlsli) by a direction, its scale at the surface the
// ray leaves, and whether the camera's surface sees it there. Register b3's path_flags (rt_camera.hlsli) hold PATH_AMBIENT.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SKY_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SKY_HLSLI_

#include "./rt_scene.hlsli"
#include "./rt_env.hlsli"
#include "./rt_camera.hlsli"

RWBuffer<float4> light_kept : register(u15);          // [0] rgb in shade, [1] rgb the sun adds, [2] the ambient, [3] base colour, [4] the game's ambient
                                                      // cube's scale to them (w 1: solved)

static const uint PATH_AMBIENT = 262144u;     // Path-Traced Ambient: a camera ray that escapes brings the sky's light
static const uint PATH_KEEP_LIGHT = 524288u;  // the learned lighting kept (the game's ambient away: Path-Traced Ambient)
static const uint PATH_KEEP_CUBE = 1073741824u;  // with it: its shade from the game's cube (KeptShade)

// The game's ambient cube's mean over its six directions (the sun texture's texels 3-8; rt_sun.cs_5_0.hlsl).
float3 AmbientCubeMean() {
  float3 mean = 0.f;
  [unroll]
  for (uint side = 3u; side < 9u; ++side) mean += sun[uint2(side, 0)].rgb;
  return mean / 6.f;
}

// Share of the game's ambient at its scale (texel 4's w) that Steady Bounce Light takes as the shade.
static const float KEPT_CUBE_SHARE = 1.f;

// The light in shade on a surface, with the game's ambient away: learned from the frames before it, so of whatever the view was
// then (ATN: too dark until toggled), or Steady Bounce Light's: the game's cube at its scale, of no view.
// [OURS OP-365: beside the light the screen shows (HitLight, rt_cache_fill) for hosts that hand over a light without their ambient;
// NVIDIA's hit adds nothing to a light that is whole: LightHoldsSky]
float3 KeptShade() {
  if ((path_flags & PATH_KEEP_CUBE) != 0u && sun[uint2(3, 0)].w != 0.f) return AmbientCubeMean() * sun[uint2(4, 0)].w * KEPT_CUBE_SHARE;
  return light_kept[0].rgb;
}

// The game's ambient cube by a direction (the sun texture's texels 3-8: +x, -x, +y, -y, +z, -z; rt_sun.cs_5_0.hlsl): its six
// colours are the whole sky the game's lighting shader takes (lighting_VS_PS c2-c7) [OURS: the sky stays the game's own
// (R-2337g:M8), and without the sky's map (rt_env.hlsli) the paths read it as it is].
float3 AmbientCube(float3 direction) {
  const float3 squared = direction * direction;
  return squared.x * sun[uint2((direction.x < 0.f) ? 4u : 3u, 0)].rgb + squared.y * sun[uint2((direction.y < 0.f) ? 6u : 5u, 0)].rgb
         + squared.z * sun[uint2((direction.z < 0.f) ? 8u : 7u, 0)].rgb;
}

// The game's ambient on a surface facing `normal` with all its sky open: the cube as the game's sun light shaders take it
// at the normal (Attila's: its y four times over, normalized; texel 6's w 0, Warhammer III's: as it is) x their scale
// (texel 4's w: 1.44 with c11.x, ATN's debug32 desert came out darker and warmer without).
float3 OpenSky(float3 normal) {
  const float3 cube_normal = (sun[uint2(6, 0)].w != 0.f) ? normalize(normal * float3(1.f, 4.f, 1.f)) : normal;
  return AmbientCube(cube_normal) * sun[uint2(4, 0)].w;
}

// OpenSky's mean over every side: the sky on what shines the same way to all sides (rt_smoke_lit.hlsli). A side axis has the share
// (1 - Int 16 y^2 / (1 + 15 y^2)) / 2 over y in [0, 1], without the 4x a third: rt_env_bake.hlsl FitMain's side_mean, whose Game's Look
// map has this mean too.
float3 OpenSkyMean() {
  const float side_mean = (sun[uint2(6, 0)].w != 0.f) ? 0.148179257f : 0.333333333f;
  const float3 sides = sun[uint2(3, 0)].rgb + sun[uint2(4, 0)].rgb + sun[uint2(7, 0)].rgb + sun[uint2(8, 0)].rgb;
  const float3 height = sun[uint2(5, 0)].rgb + sun[uint2(6, 0)].rgb;
  return (sides * side_mean + height * (1.f - 2.f * side_mean)) * (0.5f * sun[uint2(4, 0)].w);
}

// The sky's light along a path that escapes: the game's own ambient cube by the direction, scaled so its mean over
// directions is the learned shade light (`shade`, which stood for the whole sky before: bluer from above, the ground's
// colour from below now); the shade where the game gave none. With Path-Traced Ambient (the screen's shade the paths' own
// sky then) the cube by the scale learned before it (light_kept[2]), for the reflections' paths too: their requests have
// PATH_KEEP_LIGHT alone.
// With the sky's map (rt_env.hlsli) that map at `mip`, nothing learned.
float3 SkyLight(float3 direction, float3 shade, float mip) {
  if (env_fit[0].form != 0u) return EnvEval(direction, mip);
  if (sun[uint2(3, 0)].w == 0.f) return shade;
  if ((path_flags & PATH_KEEP_CUBE) != 0u) return AmbientCube(direction) * sun[uint2(4, 0)].w * KEPT_CUBE_SHARE;
  const float4 scale = light_kept[2];
  if ((path_flags & (PATH_AMBIENT | PATH_KEEP_LIGHT)) != 0u && scale.w > 0.f) return scale.rgb * AmbientCube(direction);
  return shade * AmbientCube(direction) / max(AmbientCubeMean(), 1.00006895e-4f);
}

// Path-Traced Ambient: the camera rays' sky scaled so an open surface gets the game's own ambient at its normal, in the
// game's colour and brightness (ATN's debug29-30: the learned scale's sky came out darker and warmer): OpenSky over the
// sky's light a cosine-weighted ray brings there on average. 1 without. SkyLight is the cube's faces by the direction's
// squared components (every branch), whose cosine means over the hemisphere around `normal` are (1 + n_a^2) / 8 + n_a / 4
// for face a+ and (1 + n_a^2) / 8 - n_a / 4 for a- (16 fixed directions left open walls 1.6% dark under the harness's
// cube, colours shifted up to 1.7%: reference suite I4, test/tw_rt_open_sky).
// With the sky's map EnvReceiver, for every request: the reflections' has no PATH_AMBIENT, and the wall it meets is the one the
// Light Bounce meets.
float3 SkyCalibration(float3 normal) {
  if (env_fit[0].form != 0u) return EnvReceiver(normal, OpenSky(normal));
  if ((path_flags & (PATH_AMBIENT | PATH_KEEP_LIGHT)) == 0u || sun[uint2(3, 0)].w == 0.f) return 1.f;
  const float3 shade = light_kept[0].rgb;
  const float3 base = (1.f + normal * normal) * 0.125f;
  const float3 side = normal * 0.25f;
  const float3 open = SkyLight(float3(1.f, 0.f, 0.f), shade, 0.f) * (base.x + side.x) + SkyLight(float3(-1.f, 0.f, 0.f), shade, 0.f) * (base.x - side.x)
                      + SkyLight(float3(0.f, 1.f, 0.f), shade, 0.f) * (base.y + side.y) + SkyLight(float3(0.f, -1.f, 0.f), shade, 0.f) * (base.y - side.y)
                      + SkyLight(float3(0.f, 0.f, 1.f), shade, 0.f) * (base.z + side.z) + SkyLight(float3(0.f, 0.f, -1.f), shade, 0.f) * (base.z - side.z);
  return OpenSky(normal) / max(open, 1.0001094e-4f);
}

// Path-Traced Ambient's sky test of a ray from the bounce texel's surface (a path's first ray): open with the row on and no
// grass within GRASS_AMBIENT_RANGE (Occluded's cap beside OCCLUDED_KIND_A: GRASS_STILL, the grass windows the cap exists
// for, as the trace pass's AO keeps it, D-3 1.2). A solid cut-out stops the ray in TRACE_SURFACE (X10), so no sky through
// one; CONTROL_SURFACE_CUT_OUTS_CULLED's TRACE_SURFACE culls them, and its sky test for the pixel itself stays with it
// (asked of every ray that escapes, the bounce and the reflections cost 7 to 8% more, 4K harness).
// MUTANT_BRIDGE_PATHRADIANCE_SKY_OPEN: inverted.
bool FirstSkyOpen(float3 origin, float3 direction, float range) {
  const bool open = (path_flags & PATH_AMBIENT) != 0u && !Occluded(origin, direction, min(range, GRASS_AMBIENT_RANGE), GRASS_STILL)
#if defined(OPACITY_MICROMAPS) && defined(CONTROL_SURFACE_CUT_OUTS_CULLED)
                    && !Occluded(origin, direction, range, CUT_OUTS)
#endif
      ;
#if defined(MUTANT_BRIDGE_PATHRADIANCE_SKY_OPEN) && defined(UNIFIED_PT)
  return MUTANT_LIVE ? !open : open;
#else
  return open;
#endif
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SKY_HLSLI_
