/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's camera constants (b3): the paths' (rt_path.hlsli) and the trace's histories
// (rt_trace.cs_6_5.hlsl, rt_lights.cs_6_5.hlsl), with the projection of a world position by a camera's registers and
// where the last trace saw it (after rt_scene.hlsli: the size).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CAMERA_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CAMERA_HLSLI_

#include "../rr_specular.hlsli"  // ReflectAlphaOf, MIRROR_ROUGHNESS

cbuffer Paths : register(b3) {
  float4 view_projection[4];           // this frame's camera registers: clip = (dot(position, [0]), ...)
  float4 previous_view_projection[4];  // last frame's
  uint bounce_width;
  uint bounce_height;
  uint bounce_scale;
  uint path_flags;  // PATH_* (rt_path.hlsli, and below)
  uint path_bounces;
  uint path_samples;
  float bounce_range;      // metres
  float reflection_range;  // metres (specular occlusion's reach)
  float sky_range;         // metres: what blocks Path-Traced Ambient's sky (the AO's reach, as Ray-Traced AO); the reflections'
                           // request with Reflection Reuse from ReSTIR GI: the reservoirs' reach (rt_d3d12.hpp reuse_reach_)
  uint previous_square_root;  // 1: last frame's colour holds the light's square root (rt_path.hlsli PreviousLight)
  uint previous_positions_slice;  // last frame's positions' slice of previous_positions (rt_path.hlsli)
  uint lights_in_bounce;          // Torch and Fire Light in the Light Bounce: LIGHTS_* below (rt_path.hlsli, rt_lights)
  uint reuse_tests;               // ReSTIR GI's test switches, REUSE_TEST_* (rt_reuse_bits.h; Balanced ReSTIR Light's kept light too; 0: none)
// SHaRC's scene scale (rt_sharc.hlsli, a paths request's): declared only where read, so the other shaders' bytes stay
// as they were; the probe builds keep its place before probe_mode (rt_d3d12.hpp PathConstants).
#if defined(SHARC) || defined(PATH_PROBE)
  float sharc_scene_scale;
// SHaRC's other numbers, run-time constants as in RTXPT and RTX Remix [NV: RTXPT Rtxpt\Sharc\SharcIntegration.h:35-62;
// dxvk-remix rtx_spatially_hashed_radiance_cache.h:94-163]: 48 bytes at 184, probe_mode then at 232 (rt_d3d12.hpp
// PathConstants).
  uint sharc_frames;           // frames a voxel's mean holds
  uint sharc_stale_frames;     // a voxel without samples for so many frames goes
  uint sharc_downscale;        // one update path a block of downscale x downscale render pixels
  uint sharc_flags;            // SHARC_* (rt_sharc_bits.h)
  float sharc_too_bright;      // a sample's limit in means of the voxel it is handed to (0: none)
  float sharc_cone_voxels;     // RTXPT's read gate's ray cone in voxels (0: RTX Remix's gate)
  float sharc_radiance_scale;  // the update's fixed point: counts for 1 of light
  float3 sharc_last_camera;    // the last update's camera
  float2 sharc_jitter;         // this frame's pixel in every block (0 to 1)
#endif
#if defined(PATH_PROBE)
  uint probe_mode;  // RENODX_TW_PATH_PROBE (tests): rt_path.hlsli ProbeTexel's mode, its rays a texel << 8
#endif
};
// lights_in_bounce's LIGHTS_IN_PATHS (a paths request's, every build): Torch Light in Path-Traced GI, the local lights on
// every surface a path meets, the screen's as well as one nobody saw (rt_path.hlsli SeenDiffuseLight, UnseenLight).
static const uint LIGHTS_IN_PATHS = 128u;
// A paths request's too (PATH_REGIR builds, rt_scene.hlsli): its ReGIR cells built (u76), and torch_irradiance (u75)
// this frame's (rt_lights' twins write it).
static const uint LIGHTS_REGIR = 512u;
static const uint LIGHTS_TORCH_IRRADIANCE = 1024u;
// A paths or reflections request's (every build; path_flags has no free bit): Sky Light at Path End (dlaa_bridge.h
// RT_PATH_TAIL_SKY; rt_path.hlsli PathRadiance's tail).
static const uint LIGHTS_TAIL_SKY = 2048u;
// A paths request's (every build): Short Ray Light Fix (dlaa_bridge.h RT_PATH_SHORT_RANGE; rt_path.hlsli SHORT_RANGE_ASKED).
static const uint LIGHTS_SHORT_RANGE = 4096u;
// A paths request's (every build): Ray Reconstruction denoises it (dlaa_bridge.h RT_PATH_RECONSTRUCTED; rt_path.hlsli
// the Own Sky Rays' white form, R-1819 C4).
static const uint LIGHTS_RECONSTRUCTED = 8192u;
// A reflections request's (every build): the roughness guide holds the traced lobe's linear roughness (dlaa_bridge.h
// RT_REFLECTION_LOBE_GUIDE; GuideRoughness below).
static const uint LIGHTS_LOBE_GUIDE = 16384u;
#if defined(TORCHES_IN_BOUNCE)
// lights_in_bounce in the TORCHES_IN_BOUNCE builds: its mode (bits 0-1: 1
// a local light's sample a bounce texel, its light in the bounce; 2 the bounce only theirs, a measurement; 3 Torch and
// Fire Shadows from the Light Bounce: their shadow ratio into light_ratio, the bounce without them), the light_ratio set
// written (a bounce request's) or read (a trace's), last frame's set valid, the camera moved (RT_PATH_RATIO_FOLLOW: the
// ratio's history RATIO_FRAMES_MOVING then), the addon's light shaders read a word with its top bit set as bits (a
// trace's: RT_SCENE_LIGHT_BITS, rt_lights).
static const uint LIGHTS_MODE = 3u;
static const uint LIGHTS_RATIO_MODE = 3u;
static const uint LIGHTS_RATIO_SET = 16u;
static const uint LIGHTS_RATIO_VALID = 32u;
static const uint LIGHTS_RATIO_FOLLOW = 64u;
static const uint LIGHTS_RATIO_BITS = 256u;
static const float RATIO_FRAMES = 12.f;  // the shadow ratio's history (frames)
static const float RATIO_FRAMES_MOVING = 4.f;  // at Full; half of it at Half and below (a texel spans more of a moving view)
RWTexture2D<float4> light_ratio[2] : register(u56);  // at the bounce texels: shadowed, unshadowed torch light (luminance), frames, depth (0: none)
#endif
static const uint PATH_START_PAST = 2147483648u;  // RT_START_PAST: StartPast
static const uint PATH_AMBIENT_HISTORY = 16384u;  // path_flags in the trace: last trace's ambient and positions are valid
static const uint PATH_AMBIENT_PARITY = 32768u;   // its history read from set 1 (else 0)
static const uint PATH_LIGHT_HISTORY = 131072u;   // the last trace's positions and local lights' bits are valid
static const uint PATH_TINT = 1048576u;           // Coloured Shadows: the trace writes its filter (rt_trace's tint)
static const uint PATH_TINT_GUIDES = 2097152u;    // with the diffuse albedo guide's colours

RWTexture2D<float4> ambient_positions : register(u30);  // the last trace's positions (its histories'), but with PATH_AMBIENT_KEPT
// Last frame's world positions at slice previous_positions_slice (the paths'); the other slice takes this frame's for the
// next. With PATH_AMBIENT_KEPT in a trace's flags the last trace's positions are there, at that slice: its copy was the
// frame's Light Bounce's too (rt_d3d12.hpp: one copy a frame for both histories).
Texture2DArray<float4> previous_positions : register(t11);
static const uint PATH_AMBIENT_KEPT = 65536u;  // path_flags in the trace (the paths' PATH_PERMUTE: another request's word)

// The last trace's position (its distance from the camera in w, ..\rt_positions.cs_5_0.hlsl) at its pixel.
float4 LastTracePosition(uint2 pixel) {
  return ((path_flags & PATH_AMBIENT_KEPT) != 0u) ? previous_positions[uint3(pixel, previous_positions_slice)] : ambient_positions[pixel];
}

float4 ClipOf(float3 world, float4 registers[4]) {
  const float4 position = float4(world, 1.f);
  return float4(dot(position, registers[0]), dot(position, registers[1]), dot(position, registers[2]), dot(position, registers[3]));
}

// Where `world` lies on the trace's pixels (continuous) through `registers` without the jitter's shear: rows 0 and 1 less
// their part along row 3 (nrd_d3d12.hpp Run's decomposition), which holds under a rigid, symmetric view.
float2 UnshearedScreen(float3 world, float4 registers[4]) {
  const float4 position = float4(world, 1.f);
  const float3 forward = registers[3].xyz;
  const float4 right = registers[0] - (dot(registers[0].xyz, forward) / dot(forward, forward)) * registers[3];
  const float4 up = registers[1] - (dot(registers[1].xyz, forward) / dot(forward, forward)) * registers[3];
  return (float2(dot(position, right), dot(position, up)) / dot(position, registers[3]) * float2(0.5f, -0.5f) + 0.5f) * float2(width, height);
}

// Where the last trace saw `world` (its pixel), if it saw the same surface there.
bool SeenByLastTrace(float3 world, out uint2 seen_pixel) {
  seen_pixel = 0u;
  const float4 clip = ClipOf(world, previous_view_projection);
  const float2 uv = clip.xy / max(clip.w, 9.998928e-7f) * float2(0.5f, -0.5f) + 0.5f;
  if (clip.w <= 0.f || any(uv < 0.f) || any(uv >= 1.f)) return false;
  seen_pixel = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
  const float4 seen = LastTracePosition(seen_pixel);
  return seen.w > 0.f && distance(seen.xyz, world) < 0.030005185f + 0.01f * seen.w;
}

static const uint PATH_SQUARED_LOBE = 536870912u;  // reflections: alpha = roughness^2 (ReflectAlpha)
// A reflections request's: the game's environment and the lobes' mean weight are there (rt_path.hlsli EnvironmentLight,
// LobeMeanWeight), so a traced pixel holds its whole light (share 1) and the others only their specular occlusion. The
// Light Bounce's PATH_PERMUTE: another request's word.
static const uint PATH_REFLECT_ENVIRONMENT = 65536u;

// A reflection's lobe by the G-buffer's roughness (1 - gloss), and MIRROR_ROUGHNESS: rr_specular.hlsli, the formula the
// add-ons' Ray Reconstruction roughness guide takes too.
float ReflectAlpha(float roughness) {
  return ReflectAlphaOf(roughness, (path_flags & PATH_SQUARED_LOBE) != 0u);
}

// The G-buffer roughness of a roughness guide's `guide` (rr_specular.hlsli ReflectRoughnessOf), what ReflectAlpha,
// MIRROR_ROUGHNESS and ROUGH_LIMIT take.
float GuideRoughness(float guide) {
  return ReflectRoughnessOf(guide, (lights_in_bounce & LIGHTS_LOBE_GUIDE) != 0u, (path_flags & PATH_SQUARED_LOBE) != 0u);
}

// How far along the way to the camera StartPast looks (metres): more than a trunk's difference, less than a wall's thickness matters.
static const float START_PAST_REACH = 1.5f;

// A pixel the camera sees has nothing before it on that way, but a placed mesh is one instance's shape at every place: another instance's trunk
// can stand thinner inside it (ATN's debug8: AO 0 on a trunk with a good normal, every ray hit; the same trunks without Placed Objects: none). A
// start inside sees only that shape's inside. With Rays Start Past Hidden Shapes it starts past it, the way the camera came.
float3 StartPast(float3 origin, float4 position) {
  if ((path_flags & PATH_START_PAST) == 0u) return origin;
  const float3 to_camera = normalize(sun[uint2(1, 0)].xyz - position.xyz);
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = to_camera;
  ray.TMin = 0.f;
  ray.TMax = min(START_PAST_REACH, 0.5f * position.w);
  // Solid shapes alone: no alpha test, and a leaf or blade that swayed before the pixel is nothing to start past.
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE & ~LEAVES, ray);
  query.Proceed();
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return origin;
  return origin + to_camera * (query.CommittedRayT() + SurfaceOffset(position.w));
}

// How far a place unprojected from the depth buffer can lie from its surface (metres): 4 steps of a 24-bit depth there, each
// distance^2 / (near plane x 2^24), and 16 float32 steps of the place itself (SurfaceOffset's SURFACE_OFFSET_DERIVED, whose
// comment derives both; here the near plane is the projection's own: clip z = a x clip w + b, |b| = near).
float DepthPlaceError(float distance_to_camera) {
  const float a = dot(view_projection[2].xyz, view_projection[3].xyz) / dot(view_projection[3].xyz, view_projection[3].xyz);
  const float near_plane = abs(view_projection[2].w - a * view_projection[3].w);
  return distance_to_camera * distance_to_camera * (4.f / 16777216.f) / near_plane
         + (length(sun[uint2(1, 0)].xyz) + distance_to_camera) * (16.f / 8388608.f);
}

// A quarter of a pixel at `position` (metres): NRD-Sample's PT_SHADOW_RAY_OFFSET and PT_BOUNCE_RAY_OFFSET (Shared.hlsli:117-118).
float QuarterPixel(float3 position) {
  return 0.25f * abs(dot(float4(position, 1.f), view_projection[3])) * 2.f / (float(height) * length(view_projection[1].xyz));
}

// Where a ray leaves the surface a pixel shows: from the pixel's own place along `offset_direction` (the sun's direction for the
// sun's ray) [NV: NRD-Sample GetXoffset, RaytracingShared.hlsli:126-132; TraceOpaque.cs.hlsl:665-666], by
// - a quarter of a pixel at its depth;
// - and the depth's own error: NRD-Sample traces its first hit and has none. An amount that grows with the distance and its
//   square is NVIDIA's for places from a rasterised G-buffer [NV: KickstartRT offset_ray, Reflection_Bindings.hlsli:180-189;
//   Shadows_rt.hlsli:315]. [OURS: its numbers, which NVIDIA's guide has each game try (SDK_Integration_Guide.md:760-764; the
//   defaults are 4 m at 200 m): DepthPlaceError lies along the camera's way, twice of it clears a surface up to twice as
//   edge-on to the ray as to the camera.]
// A hidden shape around the place (Rays Start Past Hidden Shapes) is looked for from the camera's side of the surface: from a
// start on its far side the way to the camera meets the surface itself, and a sail lit from behind went dark (38 % of sea1's).
float3 PixelRayStart(float4 position, float3 offset_direction) {
  float3 place = position.xyz;
  if ((path_flags & PATH_START_PAST) != 0u) {
    const float3 before = place + normalize(sun[uint2(1, 0)].xyz - place) * (2.f * SurfaceOffset(position.w));
    const float3 past = StartPast(before, position);
    if (any(past != before)) place = past;
  }
  return place + offset_direction * (QuarterPixel(position.xyz) + 2.f * DepthPlaceError(position.w));
}

// TEST_SUN_START_OURS alone: nearer than this (metres) the sun's ray also leaves its surface along the normal.
static const float SUN_START_NORMAL_REACH = 60.f;

// Where a pixel's sun ray starts: on the triangle the pixel shows, left along its face on the sun's side as a path leaves a hit
// [NV: RTXPT GBufferHelpers.hlsli:191-194; Falcor MinimalPathTracer.rt.slang:277; NRD-Sample TraceOpaque.cs.hlsl:473, :666]; where
// the short ray meets none, RTXDI's shading ray from the pixel's place.
// Judged on eight 4K views, the places exact and the ground traced where it is drawn (R-2609; mean distance of the sun's visibility
// from the traced surface's own ray, wrongly dark pixels past 20 m): this 0.0127, 1 037. The test arms and controls:
// - TEST_SUN_START_OURS, both of NRD-Sample's quarters and the depth's error: 0.0283, 13 135.
// - CONTROL_SUN_START_TWO_STEPS, two steps of SurfaceOffset: 0.0974, 88 513.
// - TEST_SUN_START_RTXPT, the place + normal x max(0.1 mm, 1e-4 x distance), TMin 0 (IntroSample DirectLightingPass.hlsl:94-98):
//   0.0433, 136 447. Its depth is 32-bit float; one step of the game's 24-bit depth is 6 cm at 1 km, its offset 10 cm.
// - RTXDI's shading ray everywhere (FullSample RAB_VisibilityTest.hlsli:84): 0.0430, 820 475. TEST_SUN_START_RTXDI is her test
//   inside reuse, 1 mm (:19): 0.1460.
// - vk_lod_clusters' hybrid word for word, TMin 1 mm x (1 + distance) (render_pathtrace_raygen.glsl:313-314): 0.0651, 14 628.
// - TEST_SUN_START_NORMAL_FAR, OURS with the normal's step at every distance: 0.0426, 49 485.
// - TEST_SUN_START_KICKSTART, (normal - view) x (c + l d + q d^2) (KickstartRT_inl.h:283-285): not in that table; 0.169 to OURS' 0.068
//   in the one before it.
// Ground drawn over the traced ground (the game's 9 cm lift) needs the ground traced where it is drawn (R-2613): the camera's ray
// meets it metres behind else.
// `skipped`: how far along `toward` the start already lies from the place (RTXDI's TMin): the grass ray's own window begins at the place.
float3 PixelSunStart(float4 position, float3 normal, float3 toward, out float skipped) {
  skipped = 0.f;
  const float3 side = (dot(normal, toward) >= 0.f) ? normal : -normal;
#if defined(TEST_SUN_START_RTXDI)
  return position.xyz + toward * 0.001f;
#elif defined(TEST_SUN_START_RTXPT)
  return position.xyz + side * max(1e-4f, 1e-4f * position.w);
#elif defined(TEST_SUN_START_KICKSTART)
  const float3 view = normalize(position.xyz - sun[uint2(1, 0)].xyz);
  return position.xyz + ((dot(normal, toward) >= 0.f) ? (normal - view) : (view - normal))
                            * (0.00174f - 0.0001547f * position.w + 0.0000996f * position.w * position.w);
#elif defined(TEST_SUN_START_NORMAL_FAR)
  return PixelRayStart(position, toward) + side * QuarterPixel(position.xyz);
#elif defined(TEST_SUN_START_OURS)  // the depth's place, a quarter pixel and twice the depth's error along the sun; nearer than 60 m the normal's quarter too
  const float3 start = PixelRayStart(position, toward);
  return (position.w < SUN_START_NORMAL_REACH) ? start + side * QuarterPixel(position.xyz) : start;
#else
  // The drawn triangle, left as a path leaves a hit [NV: RTXPT GBufferHelpers.hlsli:191-194, PathTracerHelpers.hlsli:27-32]. [OURS: a short ray
  // across the drawn place finds it, until the draws name it (R-2725); NVIDIA's raster does, vk_lod_clusters render_hybridpath_hit.glsl:32-112.]
  const float3 way = normalize(position.xyz - sun[uint2(1, 0)].xyz);
  RayDesc shown;
  shown.Origin = position.xyz - way * (2.f * SurfaceOffset(position.w));
  shown.Direction = way;
  shown.TMin = 0.f;
  shown.TMax = 4.f * SurfaceOffset(position.w);
  if (any(StartPast(shown.Origin, position) != shown.Origin)) return PixelRayStart(position, toward);  // a hidden shape around the place: past it
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) first;
  first.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE | GRASS, shown);
  while (first.Proceed()) {
    if (CANDIDATE_PASSES(first)) first.CommitNonOpaqueTriangleHit();
  }
  if (first.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    const SurfacePoint met = HitSurfacePoint(first.CommittedInstanceID() + first.CommittedGeometryIndex(), first.CommittedPrimitiveIndex(),
                                             first.CommittedTriangleBarycentrics(), first.CommittedObjectToWorld3x4(), way);
    return LeavingOrigin(met.position, (dot(met.face_normal, toward) >= 0.f) ? met.face_normal : -met.face_normal, met.error_scale);
  }
  skipped = 0.01f;
  return position.xyz + toward * skipped;  // none met [NV: RTXDI's shading ray, FullSample RAB_VisibilityTest.hlsli:84, :22-26]
#endif
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_CAMERA_HLSLI_
