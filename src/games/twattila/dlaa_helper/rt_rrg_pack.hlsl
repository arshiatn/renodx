/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD FSR Ray Regeneration's inputs (rrg_d3d12.hpp; R-2413), after what each place denoises was traced. Bindings:
// rt_rrg_constants.h. Every value is AMD's sample's form unless it says [OURS]. Sources, FidelityFX SDK 2.4.0:
// Kits\FidelityFX\denoisers\include\ffx_denoiser.h (H), docs\techniques\denoising.md (G) and the denoiser sample's
// PathTracing.cs.hlsl, UnitVector.hlsli and denoiserconfig.json (S).
// RRG_TRACE: the sun as its blocker's distance and the ambient. RRG_BOUNCE: the Light Bounce. RRG_REFLECT: the reflections
// and the specular occlusion. RRG_TORCHES: the unified mode's direct light.
// Lengths leave in metres, the campaign map's too (metres_per_unit), as the host's matrices and camera do.
// A value that is not finite never leaves: AMD keeps its inputs in a history. `precise`: a compiler that may take every
// result for a number could drop the tests on a computed value; a loaded one's hold as they are.
// Build (build.ps1): dxc -T cs_6_5 -E main -O3 -D RRG_<place> -Vn RT_RRG_PACK_<place>.
#include "../rr_specular.hlsli"
#include "./rt_nrd_normal.hlsli"
#include "./rt_rrg.hlsli"
#include "./rt_scene.hlsli"

// [OURS: the half float below RRG_FAR: a real hit on the campaign map can lie farther in metres and would turn into "met
// nothing", which is RRG_FAR alone.]
static const float RRG_FARTHEST_HIT = 65472.f;
static const uint DIM_RRG_LEAF = 50u << 12;  // rt_scene.hlsli's Random dimensions: a sun ray through leaves or cloth
static const uint DIM_RRG_ALBEDO = 62u << 12;  // the shine colour's noise

Texture2D<float4> guide_normals : register(t40);
Texture2D<float> guide_roughness : register(t41);
Texture2D<float4> guide_diffuse_albedo : register(t42);
Texture2D<float4> guide_specular_albedo : register(t43);
Texture2D<float4> game_motion : register(t44);

RWTexture2D<float> packed_depth : register(u0);
RWTexture2D<float4> packed_motion : register(u1);
RWTexture2D<unorm float4> packed_normals : register(u2);
RWTexture2D<unorm float4> packed_specular_albedo : register(u3);
RWTexture2D<unorm float4> packed_diffuse_albedo : register(u4);

#if defined(RRG_TRACE)
Texture2D<float2> sun_rays : register(t45);
Texture2D<float> ambient : register(t46);
RWTexture2D<float> packed_sun : register(u5);
RWTexture2D<unorm float> packed_ambient : register(u6);

#elif defined(RRG_BOUNCE)
Texture2D<float4> traced_light : register(t45);
Texture2D<float> traced_distance : register(t46);
RWTexture2D<float4> packed_light : register(u5);
#elif defined(RRG_REFLECT)
Texture2D<float4> traced_light : register(t45);
Texture2D<float> traced_occlusion : register(t46);
Texture2D<uint2> water_lobe : register(t48);
RWTexture2D<float4> packed_light : register(u5);
RWTexture2D<unorm float> packed_occlusion : register(u6);
Texture2D<unorm float4> specular_f0_guide : register(t47);
#elif defined(RRG_TORCHES)
Texture2D<float4> traced_diffuse : register(t45);
Texture2D<float4> traced_specular : register(t46);
RWTexture2D<float4> packed_diffuse : register(u5);
RWTexture2D<float4> packed_specular : register(u6);
#else
#error "rt_rrg_pack.hlsl: one of RRG_TRACE, RRG_BOUNCE, RRG_REFLECT, RRG_TORCHES"
#endif

// A guide's share between 0 and 1, 0 for a NaN.
float3 HeldShare(float3 share) { return select(isnan(share), 0.f, saturate(share)); }

// A share that lets light through, 1 where it is not finite: the sample's value of a pixel nothing was measured at (S:
// PathTracing.cs.hlsl, ambientOcclusion and specularOcclusion before the trace).
float HeldOcclusion(float open) { return isfinite(open) ? saturate(open) : 1.f; }

// A distance to what a ray met, world units in, metres out.
float HitMetres(float hit) { return clamp(hit * rrg.metres_per_unit, 0.f, RRG_FARTHEST_HIT); }

#if defined(RRG_TRACE)
// A checkerboard's traced pixel goes to (x >> 1, y), the other of its pair is left out (S PathTracing.cs.hlsl:383-386, 524-533).
// The last column of an odd width has no other: in the frames it is not traced its texel keeps the pixel's own value of the
// dispatch before, as in the sample.
void StoreAmbient(uint2 pixel, float open) {
  if ((rrg.flags & RRG_CHECKERBOARD) == 0u) {
    packed_ambient[pixel] = open;
  } else if (((pixel.x ^ pixel.y) & 1u) == (((rrg.flags & RRG_CHECKERBOARD_ODD) != 0u) ? 1u : 0u)) {
    packed_ambient[uint2(pixel.x >> 1u, pixel.y)] = open;
  }
}
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= rrg.size)) return;
  const int2 pixel = min(int2(id.xy * rrg.scale + rrg.scale / 2u), int2(rrg.render_size) - 1);
  const float4 position = positions[pixel];
  const float4 world = float4(position.xyz, 1.f);
  // The view's z, not position.w, the distance from the camera (rt_nrd_front.hlsl): "Linear means the depth is expressed in
  // view space (z component)" (G 2.5.2).
  precise const float view_z = dot(world, rrg.view_projection[3]);
  const float ahead = ((rrg.flags & RRG_VIEW_DOWN_Z) != 0u) ? -1.f : 1.f;  // the sign of what lies before AMD's camera
  if (!(position.w > 0.f) || !isfinite(view_z)) {
    // The sky: past the depth bounds, where the denoiser hands every signal through (H linearDepthBounds), and the sample's
    // values of a ray that met nothing.
    packed_depth[id.xy] = ahead * RRG_FAR;
    packed_motion[id.xy] = 0.f;
    packed_normals[id.xy] = 0.f;
    packed_specular_albedo[id.xy] = 0.f;
    packed_diffuse_albedo[id.xy] = 0.f;
#if defined(RRG_TRACE)
    packed_sun[id.xy] = 0.f;
    StoreAmbient(id.xy, 1.f);
#elif defined(RRG_TORCHES)
    packed_diffuse[id.xy] = 0.f;
    packed_specular[id.xy] = 0.f;
#else
    packed_light[id.xy] = float4(0.f, 0.f, 0.f, RRG_FAR);
#if defined(RRG_REFLECT)
    packed_occlusion[id.xy] = 1.f;
#endif
#endif
    return;
  }
  // A surface past the bounds goes through as it is, but only the sky holds RRG_FAR: the finish knows it by that.
  packed_depth[id.xy] = ahead * clamp(view_z * rrg.metres_per_unit, 1.f - RRG_FAR, RRG_FAR - 1.f);

  // Where the pixel was last frame, UV, y down, without jitter, and how much deeper it was: "PreviousUV - CurrentUV",
  // "PreviousLinearDepth - CurrentLinearDepth" (H motionVectors; the host's motionVectorScale is 1). The UV of the grid
  // AMD gets: where the render size is no multiple of the scale, its last texels reach past the picture.
  // The game's motion holds a moving thing's own change of depth too (RRG_GAME_DEPTH); without it the camera's part alone.
  precise float3 motion = 0.f;
  if ((rrg.flags & RRG_LAST_CAMERA) != 0u) {
    const float2 grid_pixels = float2(rrg.size * rrg.scale);
    const float3 now = float3(dot(world, rrg.view_projection[0]), dot(world, rrg.view_projection[1]), view_z);
    const float3 before = float3(dot(world, rrg.previous_view_projection[0]), dot(world, rrg.previous_view_projection[1]),
                                 dot(world, rrg.previous_view_projection[3]));
    if ((rrg.flags & RRG_GAME_MOTION) != 0u) {
      motion.xy = game_motion[pixel].xy / grid_pixels;
    } else {
      motion.xy = (before.xy / before.z - now.xy / now.z) * float2(0.5f, -0.5f) * (float2(rrg.render_size) / grid_pixels);
    }
    motion.z = ahead * (((rrg.flags & RRG_GAME_DEPTH) != 0u) ? game_motion[pixel].z : (before.z - now.z)) * rrg.metres_per_unit;
  }
  packed_motion[id.xy] = float4(all(isfinite(motion)) ? clamp(motion, -RRG_FAR, RRG_FAR) : 0.f, 0.f);

  const bool guides = (rrg.flags & RRG_GUIDES) != 0u;  // without them NRD runs (the host): a white matte surface here
  const bool squared_lobe = (rrg.flags & RRG_SQUARED_LOBE) != 0u;
  const float3 stored_guide = guide_normals[pixel].xyz;
  const float3 guide = (guides && all(isfinite(stored_guide))) ? stored_guide : 0.f;
  const float3 eye = sun[uint2(1, 0)].xyz;
  const float3 surface_normal = SurfaceNormalBy(pixel, int2(width, height), position, LoadNeighbours(pixel), rrg.view_projection, eye);
#if defined(RRG_TRACE)
  // Turned to the side the camera sees, as the rays were (rt_nrd_front.hlsl).
  precise float3 normal = NrdNormal(guide, surface_normal, eye - position.xyz);
#else
  precise float3 normal = (dot(guide, guide) > 0.5f) ? normalize(guide) : surface_normal;
#endif
  if (!(dot(normal, normal) > 0.5f) || !all(isfinite(normal))) normal = float3(0.f, 1.f, 0.f);
#if defined(RRG_REFLECT) || defined(RRG_TORCHES)
  float roughness = guides ? ReflectRoughnessOf(HeldShare(guide_roughness[pixel].xxx).x, (rrg.flags & RRG_LOBE_GUIDE) != 0u, squared_lobe) : 1.f;
  // The lobe the light was drawn or shaded with, not the G-buffer's (rt_nrd_front.hlsl), as the sample hands the roughness
  // its own reflection rays took; its alpha is the square, as here (S Sampling.hlsli SampleSpecularReflectionVector).
  roughness = sqrt(ReflectAlphaOf(roughness, squared_lobe));
#if defined(RRG_REFLECT)
  // Rays drawn from a river's waves: the guide as it is (rt_camera.hlsli TracedLobeRoughness).
  if (guides && water_lobe[pixel].x != 0u) roughness = HeldShare(guide_roughness[pixel].xxx).x;
#endif
#else
  // The lobe's too, as AMD reads it ("Linear Roughness", ffx_denoiser.h normals) and as the specular albedo beside it was made with.
  const float held = guides ? HeldShare(guide_roughness[pixel].xxx).x : 1.f;
  const float roughness = !guides ? 1.f : (((rrg.flags & RRG_LOBE_GUIDE) != 0u) ? max(held, sqrt(ReflectAlphaOf(0.f, squared_lobe))) : sqrt(ReflectAlphaOf(held, squared_lobe)));
#endif
#if defined(RRG_REFLECT)
  // With the game's environment a pixel holds its rays' light or, too rough for them, the occlusion alone (rt_path.hlsli
  // ReflectPixel: hit distance -1). Both signals share this one depth, so NRD's way, the other's pixels past the range,
  // would hand their occlusion through undenoised. AMD's tool: it mixes no two material types (G 5.4). [OURS: which pixels
  // get type 1.]
  const float4 traced = traced_light[id.xy];
  const bool light_signal = (rrg.signals & RRG_SIGNAL_INDIRECT_SPECULAR) != 0u;
  const bool light_left_out = light_signal && traced.a < 0.f;
  const float material = light_left_out ? (float(RRG_MATERIAL_LIGHT_LEFT_OUT) / 3.f) : 0.f;
#else
  const float material = 0.f;
#endif
  // The normal's octahedron as the sample writes it (S UnitVector.hlsli EncodeUnitVector_Octahedron, MIT, (C) Advanced Micro
  // Devices), not G 5.3.1's lines: their sign() is 0 on an axis, and (0, 0, -1) came back as (0, 0, 1).
  const float2 flattened = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
  const float2 side = select(flattened > 0.f, 1.f, -1.f);
  const float2 octahedron = (normal.z < 0.f) ? ((1.f - abs(flattened.yx)) * side) : flattened;
  packed_normals[id.xy] = float4(0.5f * octahedron + 0.5f, roughness, material);
  // sqrt: H specularAlbedo and diffuseAlbedo, without FFX_DENOISER_DISPATCH_NON_ENCODED_ALBEDO. The specular one is the whole
  // lobe's, not F0 (G 5.5).
  const float3 specular_share = HeldShare(guide_specular_albedo[pixel].rgb);
#if defined(RRG_REFLECT)
  // Rounded to the steps of its 10 bits, as the store does (D3D11.3 functional spec 3.2.3.6): the reflections' light is divided by
  // the stored colour, which rt_rrg_finish.hlsl multiplies by [NV: RTXDI FullSample RAB_Material.hlsli:80, ShadeSamples.hlsl:68,
  // CompositingPass.hlsl:53, :101; RTX Remix demodulate.comp.slang:629-632, 10 bits]. Without the noise of AMD's sample
  // (S PathTracing.cs.hlsl:430, :445), whose light is never divided.
  const float3 albedo_root = guides ? round(1023.f * sqrt(specular_share)) / 1023.f : 0.f;
#else
  // Against the steps of its 10 bits, as the sample (S PathTracing.cs.hlsl:430): one number a pixel for all three, before the root.
  const float dither = lerp(-1.f, 1.f, Random(uint4(id.xy, rrg.frame, DIM_RRG_ALBEDO))) / 1024.f;
  const float3 albedo_root = guides ? sqrt(saturate(abs(specular_share + dither))) : 0.f;
#endif
  packed_specular_albedo[id.xy] = float4(albedo_root, 0.f);
  packed_diffuse_albedo[id.xy] = float4(guides ? sqrt(HeldShare(guide_diffuse_albedo[pixel].rgb)) : 1.f, 0.f);

#if defined(RRG_TRACE)
  // The sun: "ray hit distance [0,FP16_MAX] where FP16_MAX is fully exposed" (G 2.5.8), 0 for a side turned away (S
  // Shadow.hlsli EvaluateHitDistance), as the trace hands it, smoke's particles with it (rt_scene.hlsli SMOKE_BY_CHANCE). Leaves
  // and cloth let a share of the light through: as many rays pass. [OURS OP-264, the same coin: AMD's sample knows no
  // see-through surface; white noise, G 5.1.3.]
  const float2 stored_ray = sun_rays[id.xy];
  const float2 ray = float2(isfinite(stored_ray.x) ? stored_ray.x : 1.f, isfinite(stored_ray.y) ? stored_ray.y : 0.f);
  const bool open = ray.x >= 1.f || (ray.x > 0.f && Random(uint4(id.xy, rrg.frame, DIM_RRG_LEAF)) < ray.x);
  packed_sun[id.xy] = open ? RRG_FAR : HitMetres(ray.y);
  StoreAmbient(id.xy, HeldOcclusion(ambient[id.xy]));
#elif defined(RRG_BOUNCE)
  // The paths store the mean of the rays' distances, at most their reach, which stands for "met nothing": the test in world
  // units, first. 1 / 512: four steps of the R16F it is stored in.
  const float hit = traced_distance[id.xy];
  const bool met = isfinite(hit) && hit < rrg.first_range * (1.f - 1.f / 512.f);
  packed_light[id.xy] = float4(HeldLight(traced_light[id.xy].rgb), met ? HitMetres(hit) : RRG_FAR);
#elif defined(RRG_REFLECT)
  const bool met = isfinite(traced.a) && traced.a < RRG_FAR && !light_left_out;
  const bool with_material = (rrg.flags & RRG_REFLECT_MATERIAL) != 0u && specular_f0_guide[pixel].a < 0.5f;
  precise float3 light = traced.rgb;
  if (with_material) light /= RrgMaterial(albedo_root);
  packed_light[id.xy] = float4(light_left_out ? 0.f : HeldLight(light), met ? HitMetres(traced.a) : RRG_FAR);
  packed_occlusion[id.xy] = (light_signal && !light_left_out) ? 1.f : HeldOcclusion(traced_occlusion[id.xy]);
#else
  // A direct light's alpha is "Undefined" (H).
  packed_diffuse[id.xy] = float4(HeldLight(traced_diffuse[id.xy].rgb), 0.f);
  packed_specular[id.xy] = float4(HeldLight(traced_specular[id.xy].rgb), 0.f);
#endif
}
