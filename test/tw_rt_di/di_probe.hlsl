/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's parts 12-17, 19, 23-30, 33, 35, 38-41 and 43: the helper's own functions on the test's inputs, a case a build (PROBE_*), each result
// where tests.cpp reads it.
#if defined(PROBE_LAST_SCENE)
#define LAST_SCENE_PASS
#define PROBE_BIAS_RAY
#elif defined(PROBE_MOVED)
#define LAST_SCENE_PASS
#endif
#define TW_POINT_LIGHT_PARTS
#if defined(PROBE_GRADIENT)
#define DI_GRADIENT
#elif defined(PROBE_SKY)
#define TW_POINT_LIGHT_PARTS
#endif
#if defined(PROBE_TORCH)
#include "../../src/games/twattila/dlaa_helper/rt_path.hlsli"
#elif defined(LOBE_SHARES)  // PROBE_SKY beside the shading's build with it: its DiMatteLeft, which tw_torch_real part 8 judges
#define main DiShadeMain
#include "../../src/games/twattila/dlaa_helper/rt_di_shade.hlsl"
#undef main
#else
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_light_tiles.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_di_surface.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_bridge.hlsli"
#endif
#if defined(PROBE_GRADIENT)
#include "../../src/games/twattila/dlaa_helper/rt_di_confidence.hlsli"
#endif

RWStructuredBuffer<float4> probe_in : register(u0, space9);   // two a thread
RWStructuredBuffer<float4> probe_out : register(u1, space9);

#if defined(PROBE_SUN) || defined(PROBE_WITH_SUN) || defined(PROBE_SKY)
// What the game adds at the surface with the whole sun. Not the pick's target: that one counts the matte colour as 0.2 or more.
float WholeSun(RAB_Surface surface) {
  const DiSun given = DiSunOf(false);
  if ((di_flags & DI_SUN) == 0u || given.toward.w == 0.f || !(given.light.w > 0.f)) return 0.f;
  return SunLightWeight(DiLightSurface(surface.texel, surface.position), -given.toward.xyz, given.light.rgb / given.light.w, sun[uint2(1, 0)].xyz, given.light.w,
                        ((di_flags & DI_SUN_SHEETS) != 0u) ? surface.transmittance : 0.f);
}
#endif

#if defined(PROBE_GRADIENT)
// What rt_di_gradient.hlsl estimates from its picks: every torch of the last list and of this one at the block's own surface, this trace's
// with a ray; the last's with one in the last trace's scene, or without where that is not kept (nothing stood before a torch then).
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= confidence_grid)) return;
  const uint shown = block_surface[id.xy].w >> 28u;
  if (shown == NO_BLOCK_SURFACE) return;
  SceneRayFlags();
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy * GRADIENT_BLOCK + uint2(shown % GRADIENT_BLOCK, shown / GRADIENT_BLOCK)), true);
  const float3 last_eye = any(di_last_eye != 0.f) ? di_last_eye : sun[uint2(1, 0)].xyz;
  float2 before = 0.f;
  float2 now = 0.f;
  float3 matte, shine;
  float2 brightness;
  [loop]
  for (uint last_torch = 0u; last_torch < listed_lights_last; ++last_torch) {
    const float3 last_place = DiLightOf(last_torch, true).place.xyz;
    DiPairLight(surface.texel, surface.position, last_torch, true, last_place, 1.f, last_eye, matte, shine, brightness);
    if ((di_flags & DI_LAST_SCENE) == 0u || DiVisible(surface.origin, last_place, surface.face, true)) before += brightness;
  }
  [loop]
  for (uint torch = 0u; torch < listed_lights; ++torch) {
    const float3 place = DiLightOf(torch, false).place.xyz;
    DiPairLight(surface.texel, surface.position, torch, false, place, 1.f, last_eye, matte, shine, brightness);
    if (DiVisible(surface.origin, place, surface.face)) now += brightness;
  }
  gradient[0][id.xy] = min(float4(abs(before - now), max(before, now)) * GRADIENT_SCALE, GRADIENT_MOST);
}
#elif defined(PROBE_TORCH)
// TorchLight (rt_path.hlsli) at a point, frame after frame (from 1), summed by block of BLOCK_FRAMES frames: a block's
// (sum, sum of squares, the exact light: every light's LightArriving where its ray gets through, frame 1 alone). PROBE_LIST: the
// lights of the whole list (else b4's: a repository without one). PROBE_LEAF: the point is one of a cloth, lit from both sides. At every
// second point the rays toward a light behind it start 1 m under the floor, which stops them all: from the wrong start they would get through.
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint points;
  uint stride;
  probe_in.GetDimensions(points, stride);
  points /= 2u;
  if (id.x >= points) return;
  SceneRayFlags();
  const float3 surface = probe_in[id.x * 2u].xyz;
  const float3 normal = probe_in[id.x * 2u + 1u].xyz;
#if defined(PROBE_LEAF)
  const float3 behind = float3(surface.x, ((id.x & 1u) != 0u) ? surface.y : -1.f, surface.z);
  const float light = Luminance(TorchLight(surface, normal, uint4(id.xy, frame, DIM_PROBE_LIGHTS), THIN_TRANSMITTANCE, behind));
#else
  const float light = Luminance(TorchLight(surface, normal, uint4(id.xy, frame, DIM_PROBE_LIGHTS)));
#endif
  float exact = 0.f;
  if (frame == 1u) {
    [loop]
#if defined(PROBE_LIST)
    for (uint index = 0u; index < listed_lights; ++index) {
#else
    for (uint index = 0u; index < light_count; ++index) {
#endif
      float3 direction;
      float light_distance;
#if defined(PROBE_LIST)
      const float arriving = Luminance(ListedLightArriving(index, surface, normal, direction, light_distance));
#else
      const float arriving = Luminance(LightArriving(index, surface, normal, direction, light_distance));
#endif
#if defined(PROBE_LEAF)
      if (arriving > 0.f && !NEE_OCCLUDED(surface, direction, VisibilityReach(light_distance, REUSE_RAY_OFFSET), PATH_RAYS_UNTIL_ROUND_2)) exact += (1.f - THIN_TRANSMITTANCE) * arriving;
      const float at_back = Luminance(ListedLightArriving(index, surface, -normal, direction, light_distance));
      if (at_back > 0.f && !NEE_OCCLUDED(behind, direction, VisibilityReach(light_distance, REUSE_RAY_OFFSET), PATH_RAYS_UNTIL_ROUND_2)) exact += THIN_TRANSMITTANCE * at_back;
#else
      if (arriving > 0.f && !NEE_OCCLUDED(surface, direction, VisibilityReach(light_distance, REUSE_RAY_OFFSET), PATH_RAYS_UNTIL_ROUND_2)) exact += arriving;
#endif
    }
  }
  probe_out[((frame - 1u) / BLOCK_FRAMES) * points + id.x] += float4(light, light * light, exact, 0.f);
}
#elif defined(PROBE_FIRST_SURFACES)
// Every STEP-th pixel's light as rt_di_shade makes it from the spatial pass's reservoir, summed by block of BLOCK_FRAMES frames
// from FIRST_FRAME: (sum, sum of squares, the exact light: every torch's DiLight where its ray gets through, FIRST_FRAME
// alone, the reservoirs' M).
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint2 measured = uint2(width, height) / STEP;
  if (any(id.xy >= measured)) return;
  SceneRayFlags();
  const uint2 pixel = id.xy * STEP + STEP / 2u;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  const RTXDI_DIReservoir reservoir = RTXDI_LoadDIReservoir(DiReservoirParameters(), pixel, DI_SHADE_ARRAY);
  float light = 0.f;
#if defined(PROBE_WITH_SUN)
  const SunPixel seen_from = SunPixelAt(int2(pixel), positions[pixel], false);
  const float whole_sun = WholeSun(surface);
  float3 colour;
  float smoke;
#endif
  if (RTXDI_IsValidDIReservoir(reservoir)) {
    const RAB_LightInfo picked = RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(reservoir), false);
    const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(picked, surface, RTXDI_GetDIReservoirSampleUV(reservoir));
    const float weight = RTXDI_GetDIReservoirInvPdf(reservoir);
#if defined(PROBE_WITH_SUN)
    if (light_sample.light == SUN_LIGHT) {
      light = whole_sun * weight * SunSeen(seen_from, surface.sun_origin, light_sample.direction, colour, smoke);
    } else
#endif
    if (light_sample.light != RTXDI_InvalidLightIndex && weight > 0.f && RAB_GetConservativeVisibility(surface, light_sample)) {
      light = Luminance(DiLight(surface.texel, surface.position, DiLightOf(light_sample.light, false), light_sample.position)) * weight;
    }
  }
  float exact = 0.f;
  if (frame == FIRST_FRAME) {
    [loop]
    for (uint torch = 0u; torch < listed_lights; ++torch) {
      const DiLocalLight lit = DiLightOf(torch, false);
      const float arriving = Luminance(DiLight(surface.texel, surface.position, lit, lit.place.xyz));
      if (arriving > 0.f && DiVisible(surface.origin, lit.place.xyz, surface.face)) exact += arriving;
    }
#if defined(PROBE_WITH_SUN)
    [loop]
    for (uint point_index = 0u; point_index < 256u; ++point_index) {
      const float2 uv = (float2(point_index % 16u, point_index / 16u) + float2(Random(uint4(pixel, point_index, 77u)), Random(uint4(pixel, point_index, 78u)))) / 16.f;
      exact += whole_sun / 256.f * SunSeen(seen_from, surface.sun_origin, SunLightPoint(sun[uint2(0, 0)].xyz, uv), colour, smoke);
    }
#endif
  }
  probe_out[((frame - FIRST_FRAME) / BLOCK_FRAMES) * measured.x * measured.y + id.y * measured.x + id.x] += float4(light, light * light, exact, reservoir.M);
}
#elif defined(PROBE_SUN)
// Every STEP-th pixel's light, the torches' (di_light) and K times what the whole sun adds there, summed by block of BLOCK_FRAMES
// frames from FIRST_FRAME, two values a pixel: (sum, sum of squares, K's sum, V's sum), (the exact V: DISK_POINTS squared points
// of the disk from the pixel's start, a sun of which its rim alone is seen counts as RIM; the whole sun's light; the exact torches' light, all FIRST_FRAME alone; the frames with a
// share that rt_di_shade.hlsl does not promise).
RWTexture2D<float2> sun_share : register(u128);
static const uint DISK_POINTS = 32u;
static const uint RIM_POINTS = 256u;  // no gap to a straight edge over 1e-4 of the radius
static const float RIM = 1.0e-6f;
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint2 measured = uint2(width, height) / STEP;
  if (any(id.xy >= measured)) return;
  SceneRayFlags();
  const uint2 pixel = id.xy * STEP + STEP / 2u;
  const float4 position = positions[pixel];
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  const bool in_memory = RAB_IsSurfaceValid(surface);
  const float2 share = sun_share[pixel];
  float whole_sun = 0.f;
  bool promised = share.x == share.y;  // the sky, and a surface without a memory
  if (position.w <= 0.f) {
    promised = all(share == 1.f);
  } else if (in_memory) {
    whole_sun = WholeSun(surface);
    promised = (share.x > 0.f) ? share.y > 0.f : (share.y == 0.f || abs(share.y - visibility[pixel]) < 0.0005f);
  }
  const float light = Luminance(di_light[0][pixel].rgb) + whole_sun * share.x;
  float3 exact = 0.f;
  if (frame == FIRST_FRAME && position.w > 0.f) {
    const SunPixel seen_from = SunPixelAt(int2(pixel), position, false);
    [loop]
    for (uint point_index = 0u; point_index < DISK_POINTS * DISK_POINTS; ++point_index) {
      const float2 jitter = float2(Random(uint4(pixel, point_index, 77u)), Random(uint4(pixel, point_index, 78u)));
      const float3 direction = SunLightPoint(sun[uint2(0, 0)].xyz, (float2(point_index % DISK_POINTS, point_index / DISK_POINTS) + jitter) / DISK_POINTS);
      float3 colour;
      float smoke;
      exact.x += SunSeen(seen_from, in_memory ? surface.sun_origin : PixelSunStart(seen_from.position, seen_from.normal, direction), direction, colour, smoke);
    }
    exact.x /= DISK_POINTS * DISK_POINTS;
    [loop]
    for (uint rim_index = 0u; exact.x <= 0.f && rim_index < RIM_POINTS; ++rim_index) {
      const float3 direction = SunLightPoint(sun[uint2(0, 0)].xyz, float2(1.f, float(rim_index) / RIM_POINTS));
      float3 colour;
      float smoke;
      if (SunSeen(seen_from, in_memory ? surface.sun_origin : PixelSunStart(seen_from.position, seen_from.normal, direction), direction, colour, smoke) > 0.f) exact.x = RIM;
    }
    exact.y = whole_sun;
    [loop]
    for (uint torch = 0u; torch < listed_lights; ++torch) {
      const DiLocalLight lit = DiLightOf(torch, false);
      const float arriving = in_memory ? Luminance(DiLight(surface.texel, surface.position, lit, lit.place.xyz)) : 0.f;
      if (arriving > 0.f && DiVisible(surface.origin, lit.place.xyz, surface.face)) exact.z += arriving;
    }
  }
  const uint at = 2u * (((frame - FIRST_FRAME) / BLOCK_FRAMES) * measured.x * measured.y + id.y * measured.x + id.x);
  probe_out[at] += float4(light, light * light, share);
  probe_out[at + 1u] += float4(exact, promised ? 0.f : 1.f);
}
#elif defined(PROBE_SKY)
// Every STEP-th pixel's light with the sky in the memory, summed by block of BLOCK_FRAMES measured frames (each EVERY-th from FIRST_FRAME), two
// values a pixel: (di_sky's sum, its squares', the sum of the torches' light and K times the whole sun's, its squares'), (FIRST_FRAME alone: the
// exact sky, SKY_POINTS squared cosine rays from where the paths' first rays start, never from the memory's own start, on a sheet as many from
// behind; the exact rest, DISK_POINTS squared points of the disk and a ray to every torch, on a sheet by sheet_truth.hlsli; the share that cloth lets
// through; di_sky's mark). With LOBE_SHARES the torches stand over their surfaces, and a real one's matte light has what the shine leaves of it.
#include "./sheet_truth.hlsli"
#if !defined(LOBE_SHARES)
RWTexture2D<float2> sun_share : register(u128);
#endif
static const uint DISK_POINTS = 16u;
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint2 measured = uint2(width, height) / STEP;
  if (any(id.xy >= measured)) return;
  SceneRayFlags();
  const uint2 pixel = id.xy * STEP + STEP / 2u;
  const float4 position = positions[pixel];
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  const bool in_memory = RAB_IsSurfaceValid(surface);
  const float whole_sun = in_memory ? WholeSun(surface) : 0.f;
  const float sky = Luminance(di_sky[pixel].rgb);
  const float rest = Luminance(di_light[0][pixel].rgb + di_light[1][pixel].rgb) + whole_sun * sun_share[pixel].x;
  float3 exact = 0.f;
  if (frame == FIRST_FRAME && position.w > 0.f) {
    exact.z = THIN_TRANSMITTANCE;
    // Without a memory too the G-buffer's, as the paths' guide has it.
    const uint drawn = light_surface[pixel].x;
    const float3 drawn_normal = float3(drawn & 0xFFu, (drawn >> 8u) & 0xFFu, (drawn >> 16u) & 0xFFu) * (2.f / 255.f) - 1.f;
    const bool is_drawn = (drawn & 0xFFFFFFu) != 0u && dot(drawn_normal, drawn_normal) > 9.99895e-7f;
    float3 normal = in_memory ? surface.normal : (is_drawn ? normalize(drawn_normal) : SurfaceNormal(int2(pixel), position));
    const float3 start = BounceOrigin(StartPlace(position), normal, Planar(int2(pixel), position, normal), view_projection[1], view_projection[3]);
    // Where the draw gave its triangle: from the drawn place, nothing from under it, and one sheet seen from behind has its other side's normal.
    const DrawnFace drawn_face = DrawnFaceAt(int2(pixel), StartPlace(position));
    if (!drawn_face.plant && dot(normal, drawn_face.normal) < -0.5f) normal = -normal;
    // On a sheet both sides of the normal, each with its share and from its own side, a paths' step off.
    const float through = LightSurfaceThrough(light_surface[pixel]);
    const float step_off = PlacesFromEye() ? QuarterPixel(position.xyz) : SurfaceOffset(position.w);
    [loop]
    for (uint ray = 0u; ray < 2u * SKY_POINTS * SKY_POINTS; ++ray) {
      const uint point_index = ray / 2u;
      const bool back = (ray & 1u) != 0u;
      if (back && through == 0.f) continue;
      const float2 jitter = float2(Random(uint4(pixel, point_index, 79u)), Random(uint4(pixel, point_index, 80u)));
      const float2 place = (float2(point_index % SKY_POINTS, point_index / SKY_POINTS) + jitter) / SKY_POINTS;
      const float3 facing = back ? -normal : normal;
      float3 from = (through > 0.f) ? position.xyz + facing * step_off : start;
      const float3 direction = CosineDirection(facing, place.x, place.y);
      DrawnFace side = drawn_face;
      if (back) side.normal = -side.normal;
      if (any(side.normal != 0.f)) from = RayStart(position.xyz, side, direction);
      const float t_min = RayBegin(side, PATH_RAY_TMIN);
      if (!UnderFace(side, direction) && FirstSkyOpen(from, direction, sky_range, t_min) && !SURFACE_OCCLUDED_FROM(from, direction, t_min, sky_range)) {
        exact.x += (back ? through : 1.f - through) * Luminance(SkyLight(direction, KeptShade(), 0.f) * SkyCalibration(facing));
      }
    }
    exact.x /= SKY_POINTS * SKY_POINTS;
    const SunPixel seen_from = SunPixelAt(int2(pixel), position, false);
    [loop]
    for (uint point_index = 0u; in_memory && point_index < DISK_POINTS * DISK_POINTS; ++point_index) {
      const float2 jitter = float2(Random(uint4(pixel, point_index, 77u)), Random(uint4(pixel, point_index, 78u)));
      const float3 toward = SunLightPoint(sun[uint2(0, 0)].xyz, (float2(point_index % DISK_POINTS, point_index / DISK_POINTS) + jitter) / DISK_POINTS);
      float3 colour;
      float smoke;
      exact.y += whole_sun / (DISK_POINTS * DISK_POINTS)
                 * SunSeen(seen_from, LightRayStart(surface.sun_origin, surface.face, toward), toward, colour, smoke, RayBegin(surface.face, SHADE_RAY_OFFSET));
    }
    [loop]
    for (uint torch = 0u; in_memory && torch < listed_lights; ++torch) {
      const DiLocalLight lit = DiLightOf(torch, false);
      bool behind;
#if defined(LOBE_SHARES)
      float3 matte, shine;
      behind = false;
      DiLight(uint4(surface.texel.xyz, surface.texel.w & 0xFFu), surface.position, lit, lit.place.xyz, matte, shine);
      const float3 left = (lit.real ? DiMatteLeft(pixel, surface, normalize(lit.place.xyz - surface.position), true) : (float3)1.f) * (1.f - through);
      const float arriving = Luminance(matte * left * TwPointLightMatteColour(DiLightSurface(surface.texel, surface.position)) + shine);
#else
      const float arriving = Luminance(SheetLight(surface.texel, surface.position, lit, lit.place.xyz, behind));
#endif
      float3 torch_start = behind ? surface.position - surface.normal * SurfaceOffset(surface.depth) : surface.origin;
      DrawnFace torch_side = surface.face;
      if (behind) torch_side.normal = -torch_side.normal;
      if (any(torch_side.normal != 0.f)) torch_start = surface.position;
      if (arriving > 0.f && DiVisible(torch_start, lit.place.xyz, torch_side)) exact.y += arriving;
    }
  }
  const uint at = 2u * (((frame - FIRST_FRAME) / EVERY / BLOCK_FRAMES) * measured.x * measured.y + id.y * measured.x + id.x);
  probe_out[at] += float4(sky, sky * sky, rest, rest * rest);
  probe_out[at + 1u] += float4(exact, (frame == FIRST_FRAME) ? di_sky[pixel].w : 0.f);
}
#elif defined(PROBE_LEAST)
// Every pixel's kept pick, light 0, the sun or the sky: (RTXDI's weight, what rt_di_shade made of it, red, that light at the surface's real colour,
// red, 1 where a light was kept). The sun's: its share K, and 1. The sky's weight holds its direction's chance: here it is what the weight makes of
// the light from there over the open sky, which is the third; both without the base colour, as di_sky is.
RWTexture2D<float2> sun_share : register(u128);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= width || id.y >= height) return;
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(id.xy), false);
  const RTXDI_DIReservoir reservoir = RTXDI_LoadDIReservoir(DiReservoirParameters(), id.xy, DI_SHADE_ARRAY);
  if (RTXDI_IsValidDIReservoir(reservoir) && RTXDI_GetDIReservoirLightIndex(reservoir) == SKY_LIGHT) {
    const RAB_LightSample sky = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(SKY_LIGHT, false), surface, RTXDI_GetDIReservoirSampleUV(reservoir));
    const float open = SkyLight(surface.normal, KeptShade(), 0.f).r * SkyCalibration(surface.normal).r;
    probe_out[id.y * width + id.x] = float4(SkyArriving(surface, sky.direction).r / sky.solid_angle_pdf * RTXDI_GetDIReservoirInvPdf(reservoir) / open, di_sky[id.xy].r, open, 1.f);
    return;
  }
  const bool of_sun = RTXDI_GetDIReservoirLightIndex(reservoir) == SUN_LIGHT;
  const DiLocalLight torch = DiLightOf(0u, false);
  probe_out[id.y * width + id.x] = float4(RTXDI_GetDIReservoirInvPdf(reservoir), of_sun ? sun_share[id.xy].x : (di_light[0][id.xy].r + di_light[1][id.xy].r),
                                          of_sun ? 1.f : DiLight(surface.texel, surface.position, torch, torch.place.xyz).r, RTXDI_IsValidDIReservoir(reservoir) ? 1.f : 0.f);
}
#else
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint inputs;
  uint stride;
  probe_in.GetDimensions(inputs, stride);
  if (id.x >= inputs / 2u) return;
  const float4 first = probe_in[id.x * 2u];
  const float4 second = probe_in[id.x * 2u + 1u];
#if defined(PROBE_VOLUME)
  // (the volume's centre, its radius), (the light).
  probe_out[id.x] = RAB_GetLightTargetPdfForVolume(RAB_LoadLightInfo((uint)second.x, false), first.xyz, first.w);
#elif defined(PROBE_SPHERE)
  // (the surface's ray origin, uv.x), (the light, uv.y).
  RAB_Surface surface = RAB_EmptySurface();
  surface.origin = first.xyz;
  const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(RAB_LoadLightInfo((uint)second.x, false), surface, float2(first.w, second.y));
  probe_out[id.x] = float4(light_sample.position, RAB_LightSampleSolidAnglePdf(light_sample));
#elif defined(PROBE_MATERIALS)
  // Two light surface texels.
  RAB_Surface a = RAB_EmptySurface();
  RAB_Surface b = RAB_EmptySurface();
  a.texel = asuint(first);
  b.texel = asuint(second);
  probe_out[id.x] = RAB_AreMaterialsSimilar(RAB_GetMaterial(a), RAB_GetMaterial(b)) ? 1.f : 0.f;
#elif defined(PROBE_NEIGHBOUR)
  // A pixel, in the picture or past its edge.
  probe_out[id.x] = float4(RAB_ClampSamplePositionIntoView(int2(first.xy), false), 0.f, 0.f);
#elif defined(PROBE_PLACE)
  // (a surface's distance, what its kept start holds beside the offset).
  probe_out[id.x] = AtDrawnPlace(float4(0.f, 0.f, 0.f, f16tof32(f32tof16(first.y))), float4(0.f, 0.f, 0.f, first.x)) ? 1.f : 0.f;
#elif defined(PROBE_BIAS_RAY)
  // The current and the previous surface's ray origins; the light 0's centre.
  SceneRayFlags();
  RAB_Surface current = RAB_EmptySurface();
  RAB_Surface previous = RAB_EmptySurface();
  current.origin = first.xyz;
  previous.origin = second.xyz;
  RAB_LightSample light_sample = RAB_EmptyLightSample();
  light_sample.position = lights[0].xyz;
  light_sample.light = 0u;
#if defined(PROBE_SUN_RAY)
  // The sun straight above, its rays' starts the torches'.
  current.sun_origin = first.xyz;
  previous.sun_origin = second.xyz;
  light_sample.direction = float3(0.f, 1.f, 0.f);
  light_sample.light = SUN_LIGHT;
#endif
  probe_out[id.x] = RAB_GetTemporalConservativeVisibility(current, previous, light_sample) ? 1.f : 0.f;
#elif defined(PROBE_MOVED)
  // (a pixel, how far from the vertical its rays' start leans: sine, cosine): whether the last trace's surface there moved, whether
  // its history sees a torch half a metre over today's, and the last list's torch 0 for that history against today's surface: the
  // target's share of today's, how far its point is from today's (metres).
  const uint2 pixel = uint2(first.xy);
  SceneRayFlags();
  const float4 now = positions[pixel];
  const float4 seen = LastTracePosition(pixel);
  RAB_Surface current = RAB_EmptySurface();
  RAB_Surface previous = RAB_EmptySurface();
  current.position = now.xyz;
  current.depth = now.w;
  current.normal = float3(0.f, 1.f, 0.f);
  current.texel = uint4(0x80FF80u, 0x808080u, 0u, TW_POINT_LIGHT_SLM);
  current.members = 0xFFFFFFFFu;
  previous = current;
  current.origin = now.xyz + float3(0.f, SurfaceOffset(now.w), 0.f);
  di_today = current;
  previous.position = seen.xyz;
  previous.depth = seen.w;
  previous.origin = seen.xyz + SurfaceOffset(seen.w) * float3(first.zw, 0.f);
#if defined(PROBE_DRAWN)  // both are drawn places with their triangle's normal, their rays' starts too (rt_di_initial)
  current.face = DrawnFaceOf(geo_normals[pixel]);
  current.origin = now.xyz;
  previous.face = LastTraceFace(int2(pixel));
  previous.origin = seen.xyz;
#endif
  RAB_LightSample light_sample = RAB_EmptyLightSample();
  light_sample.position = now.xyz + float3(0.f, 0.5f, 0.f);
  light_sample.light = 0u;
  light_sample.moved = DiHistoryMoved(previous, 0u);
  const RAB_LightInfo torch = RAB_LoadLightInfo(0u, true);
  const RAB_LightSample of_history = RAB_SamplePolymorphicLight(torch, previous, 0.25f);
  const RAB_LightSample of_today = RAB_SamplePolymorphicLight(torch, current, 0.25f);
  probe_out[id.x] = float4(light_sample.moved ? 1.f : 0.f, RAB_GetTemporalConservativeVisibility(current, previous, light_sample) ? 1.f : 0.f,
                           RAB_GetLightSampleTargetPdfForSurface(of_history, previous) / RAB_GetLightSampleTargetPdfForSurface(of_today, current),
                           distance(of_history.position, of_today.position));
#elif defined(PROBE_LAST_LIGHT)
  // A light of the last trace's: its place and reach, or its colour and falloff.
  const DiLocalLight last = DiLightOf((uint)first.x, true);
  probe_out[id.x] = (first.y == 0.f) ? last.place : float4(last.colour, last.linear_falloff ? 1.f : 0.f);
#elif defined(PROBE_PARAMETERS)
  const RTXDI_DISpatialResamplingParameters parameters = DiSpatialParameters();
  const float4 values[3] = {
      float4(parameters.numSamples, parameters.numDisocclusionBoostSamples, parameters.targetHistoryLength, parameters.discountNaiveSamples),
      float4(parameters.neighborOffsetSamplingMode, parameters.biasCorrectionMode, parameters.enableMaterialSimilarityTest,
             di_settings.temporalResamplingParams.maxHistoryLength),
      float4(parameters.samplingRadius, parameters.depthThreshold, parameters.normalThreshold, 0.f)};
  probe_out[id.x] = values[min(id.x, 2u)];
#elif defined(PROBE_HISTORY_TESTS)
  // (a pixel of the floor), (its light surface's normal).
  const uint2 pixel = uint2(first.xy);
  RAB_Surface surface = RAB_EmptySurface();
  surface.position = positions[pixel].xyz;
  surface.depth = positions[pixel].w;
  surface.normal = second.xyz;
  RTXDI_RandomSamplerState rng = RabSampler(uint4(id.xy, frame, DIM_DI_TEMPORAL));
  const RTXDI_DITemporalResamplingParameters parameters = DiTemporalParameters(pixel, surface, rng);
  probe_out[id.x] = float4(parameters.depthThreshold, parameters.normalThreshold, parameters.maxHistoryLength, 0.f);
#elif defined(PROBE_MOTION)
  // (a surface's place), (its pixel).
  RAB_Surface surface = RAB_EmptySurface();
  surface.position = first.xyz;
  surface.view_depth = ClipOf(surface.position, view_projection).w;
  probe_out[id.x] = float4(DiMotion(uint2(second.xy), surface), 0.f);
#endif
}
#endif
