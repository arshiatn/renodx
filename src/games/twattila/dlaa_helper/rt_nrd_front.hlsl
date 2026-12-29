/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's NRD's inputs (nrd_d3d12.hpp), after what each denoises was traced, on the trace's bindings. The view depth and
// the normal always: the one the rays were spread around [NV: NRD-Sample TraceOpaque.cs.hlsl:518, sandbox 515d0d5], the
// G-buffer's where the request's guides hold it (GuidesHeld), else from the depth as the rays' start. The sun's and the
// ambient's is turned to the side the camera sees (rt_nrd_normal.hlsli), as their rays'; the Light Bounce's and the
// reflections' is the guide's as it is: their own request wrote the one its light stands about there (rt_reflect_normal.cs_6_5.hlsl:
// RT_SOLID_NORMAL behind the paths, RT_REFLECT_NORMAL behind the reflections). NRD_FRONT_SUN (SIGMA;
// rt_trace.cs_6_5.hlsl: each pixel's ray toward a point of the sun's disk, its lit share and blocker's distance): the
// penumbra's world radius and the share that came through what blocked it (leaves, cloth, smoke; one ray under NRD) as its
// translucency. NRD_FRONT_AMBIENT (REBLUR's occlusion): the rays' mean compressed hit distance as rt_trace made it
// (a miss 2). NRD_FRONT_BOUNCE (REBLUR on the Light Bounce, a texel each bounce_scale render pixels): its
// light and hit distance. NRD_FRONT_REFLECT (REBLUR on the reflections): their light and hit distance packed in place.
// NRD_FRONT_REFLECT_OCCLUSION (REBLUR's specular occlusion, with the game's environment in the rays' light alone): the
// rays' mean compressed hit distance, half of it left by rt_path.hlsli ReflectPixel in the specular occlusion. NRD_FRONT_PAIR
// (REBLUR_DIFFUSE_SPECULAR, R-2412): the torches' raw pair (rt_di_shade.hlsl DI_PAIR) and the paths' light and hit distance
// joined in the denoiser's own two inputs, one denoiser for both [NV: RTXDI FullSample fdbd9b3 ShadingHelpers.hlsli:125-205]; with
// PAIR_PATHS_SHINE the paths' shine too, over its colour, both parts of the light at the one distance of the path's first ray [NV: the same,
// PT/FinalShading.hlsl:176-197].
// NRD_FRONT_LATE_BOUNCE with LATE_SURFACE (REBLUR on the light that bounces onto the solid late surfaces, rt_late_path.hlsl): their
// light and hit distance packed in place, sky's depth where none stands [NV: RTXPT 303b408 Sample.cpp:3598-3633 and
// PostProcess.hlsl:120-236, one denoiser a layer of surfaces, each with that layer's depth and normal].
// Build (build.ps1, with NRD's Shaders folder): dxc -T cs_6_5 -D NRD_FRONT_<signal> -Vn RT_NRD_FRONT_<signal>.
#include "./rt_scene.hlsli"
#include "NRD.hlsli"

static const float SKY_VIEW_Z = 1.0e7f;  // metres: past NRD's range (nrd_d3d12.hpp)
#if defined(NRD_FRONT_PAIR)
static const float METAL_MATERIAL = 1.f;  // [NV: NRD-Sample a4f1be9 Shared.hlsli:61 MATERIAL_ID_METAL], the id material_id.hlsli leaves free
static const float STRAND_MATERIAL = 2.f;  // nrd_settings.hpp NRD_STRAND_MATERIAL
static const float NRD_STRAND_METRES = 80e-6f;  // nrd_settings.hpp's
#endif

#if defined(NRD_FRONT_BOUNCE)
#include "./rt_checkerboard.hlsli"
#else
// view_projection (b3: the trace's, or the reflections' request's: the camera NRD's Run takes apart); path_flags
// (REFLECT: ReflectAlpha). The Light Bounce's request has its own (b2).
#include "./rt_camera.hlsli"
#endif
#include "./rt_nrd_normal.hlsli"
#include "../material_id.hlsli"

Texture2D<float4> guide_normals : register(t12);  // world normals (x 0: none); a: NRD's material id, + GUIDE_LIT_BEHIND or GUIDE_GLINT, + NO_SHINE_MARK (material_id.hlsli)
#if defined(NRD_FRONT_SUN) || defined(NRD_FRONT_AMBIENT)
static const uint PATH_GUIDES = 64u;          // rt_path.hlsli's bit, in the trace's path_flags: the guides hold this frame's normals
static const uint PATH_AO_OPEN_SHARE = 512u;  // rt_trace.cs_6_5.hlsl's: Faster AO, whose rays spread around the depth's normal
#if defined(NRD_FRONT_SUN)
bool GuidesHeld() { return (path_flags & PATH_GUIDES) != 0u; }
#else
bool GuidesHeld() { return (path_flags & (PATH_GUIDES | PATH_AO_OPEN_SHARE)) == PATH_GUIDES; }
#endif
#if defined(NRD_FRONT_AMBIENT)
static const uint PATH_AO_SIGNAL = 256u;  // rt_trace.cs_6_5.hlsl's: it wrote the ambient's signal itself (R16)
#endif
#elif defined(NRD_FRONT_REFLECT) || defined(NRD_FRONT_REFLECT_OCCLUSION)
bool GuidesHeld() { return true; }  // a reflections request always has them
#elif defined(NRD_FRONT_PAIR)
#define TW_POINT_LIGHT_PARTS
#include "./rt_di_store.hlsli"
#include "./rt_nrd_pair.h"
#include "./rt_nrd_pair_colour.hlsli"
cbuffer Pair : register(b2) {  // behind the request's own words (rt_d3d12.hpp)
  uint pair_width : packoffset(c4.x);
  uint pair_height : packoffset(c4.y);
  float pair_strength : packoffset(c4.z);  // the Light Bounce's Strength, on the paths alone [OURS: the finish takes it out again, so NRD weighs the light the picture gets]
  uint pair_flags : packoffset(c4.w);      // PAIR_*
};
bool GuidesHeld() { return (pair_flags & PAIR_GUIDES) != 0u; }
#endif

#if defined(NRD_FRONT_LATE_BOUNCE)
#include "./rt_late_bounce.hlsli"
RWTexture2D<float> view_z : register(u188);
RWTexture2D<unorm float4> normal_roughness : register(u189);
RWTexture2D<float4> signal : register(u190);  // in: light, a the mean compressed hit distance; out: packed
#elif defined(NRD_FRONT_SUN) && defined(LATE_SURFACE)
// The late surfaces' own SIGMA (rt_late_sun.hlsl) [NV: RTXPT Sample.cpp:3598-3633, one denoiser a layer]; without one: the sky's.
#include "./rt_late_surface.hlsli"
RWTexture2D<float2> sun_rays : register(u135);
#if defined(LATE_SOLID_VIEWS)  // the solid layer's
RWTexture2D<float> view_z : register(u140);
RWTexture2D<unorm float4> normal_roughness : register(u141);
RWTexture2D<float> penumbra : register(u142);
RWTexture2D<unorm float4> translucency : register(u143);
#else
RWTexture2D<float> view_z : register(u136);
RWTexture2D<unorm float4> normal_roughness : register(u137);
RWTexture2D<float> penumbra : register(u138);
RWTexture2D<unorm float4> translucency : register(u139);
#endif
RWTexture2D<unorm float4> tint : register(u134);  // late_tint: 1 - the sun light's filter, as rt_late_sun wrote it
static const float LIT_FROM = 0.999f;
#elif defined(NRD_FRONT_SUN)
RWTexture2D<float2> sun_rays : register(u2);
RWTexture2D<float> view_z : register(u40);
RWTexture2D<unorm float4> normal_roughness : register(u41);
RWTexture2D<float> penumbra : register(u42);
RWTexture2D<unorm float4> translucency : register(u43);
RWTexture2D<unorm float4> tint : register(u35);  // Coloured Shadows (PATH_TINT): 1 - the sun light's filter, as rt_trace wrote it
static const float LIT_FROM = 0.999f;
#elif defined(NRD_FRONT_BOUNCE)
RWTexture2D<float4> bounce : register(u9);
RWTexture2D<float> hit_distance : register(u44);
RWTexture2D<float> view_z : register(u45);
RWTexture2D<unorm float4> normal_roughness : register(u46);
RWTexture2D<float4> signal : register(u47);
#if defined(NRD_SH)
// The SH mode's (REBLUR_DIFFUSE_SH): `signal` is IN_DIFF_SH0, this IN_DIFF_SH1; in: the light's mean direction (rt_path.hlsli,
// rt_gi_final.hlsl nrd_direction), out: packed.
RWTexture2D<float4> signal_direction : register(u119);
#endif
cbuffer Bounce : register(b2) {
  float4 view_projection[4];
  uint bounce_width;
  uint bounce_height;
  uint bounce_scale;
  uint bounce_guides;  // 1: the G-buffer guides hold this frame's; 2: hit_distance is compressed already, else metres; from 4 on: rt_camera.hlsli bounce_field
};
bool GuidesHeld() { return (bounce_guides & 1u) != 0u; }
#if defined(NRD_BOUNCE_MOTION)
// R-1814 (swd_1211 B3): the Light Bounce REBLUR's IN_MV, surface motion with the objects' ("old = new + MV", 2D
// screen-space, non-jittered) [NV: NRD README.md:437-442], at its grid: the render pixels' motion (rt_d3d12.hpp
// motion_, pixels) at each texel's centre pixel, in texels (/ bounce_scale); nrd_d3d12.hpp's
// motionVectorScale (1 / the denoiser's size) makes it uv. z, the change of the view depth, is that pixel's as it is
// (dlaa_bridge.h RT_SCENE_MOTION_DEPTH; a motion with two channels reads 0). RENODX_TW_TEST_NRD_CAMERA_MOTION
// keeps camera-only.
Texture2D<float4> render_motion : register(t16);
RWTexture2D<float4> bounce_motion : register(u89);
#endif
#elif defined(NRD_FRONT_PAIR)
Texture2D<float> guide_roughness : register(t14);  // the G-buffer's linear roughness, as NRD wants it (README IN_NORMAL_ROUGHNESS)
Texture2D<unorm float4> specular_f0_guide : register(t35);  // dlaa_bridge.h Shared::specular_f0, read with PAIR_PATHS_SHINE
RWTexture2D<float4> reflection : register(u20);             // the paths' shine, read with PAIR_PATHS_SHINE: the finish replaces it
// With PAIR_MIRRORS: rt_pt_psr.hlsli's, and the way to the surface the mirrors show (PtStorePsr).
Texture2D<float4> guide_albedo : register(t13);
Texture2D<float4> render_motion : register(t16);
RWTexture2D<float> mirrored_way : register(u31);    // metres
RWTexture2D<float4> pt_psr_motion : register(u148);  // out: every pixel's motion, NRD's IN_MV [NV: PT/FinalShading.hlsl:196-209]; w PT_PSR_STAMP's number where a mirror shows something, else 0
RWTexture2D<float4> pt_psr_normal : register(u149);
RWTexture2D<uint> pt_psr_albedo : register(u150);    // out: the colour the matte light was divided by
RWTexture2D<uint> pt_psr_specular : register(u151);  // out: the shine's
RWTexture2D<uint> pt_psr_light : register(u196);
RWTexture2D<unorm float> pair_threshold_mix : register(u197);  // out: NRD's IN_DISOCCLUSION_THRESHOLD_MIX
RWTexture2D<float4> bounce : register(u9);
RWTexture2D<float> hit_distance : register(u44);
RWTexture2D<uint4> light_surface : register(u78);    // rt_di_surface.hlsli's, read with PAIR_TORCHES: what their light was shaded on
RWTexture2D<float4> pair_diffuse : register(u120);   // in: the torches' matte light, metres to the light; out: packed
RWTexture2D<float4> pair_specular : register(u121);  // in: the shine over its colour, metres; out: packed
RWTexture2D<float> view_z : register(u122);
RWTexture2D<unorm float4> normal_roughness : register(u123);
#if defined(PAIR_TARGET_APART)
// The caller's own two targets (R-2413; -D PAIR_OUT_DIFFUSE=u<n> -D PAIR_OUT_SPECULAR=u<n>), the raw pair left as it is.
RWTexture2D<float4> pair_out_diffuse : register(PAIR_OUT_DIFFUSE);
RWTexture2D<float4> pair_out_specular : register(PAIR_OUT_SPECULAR);
#else
#define pair_out_diffuse pair_diffuse
#define pair_out_specular pair_specular
#endif
#elif defined(NRD_FRONT_REFLECT)
Texture2D<float> guide_roughness : register(t14);
RWTexture2D<float> view_z : register(u48);
RWTexture2D<unorm float4> normal_roughness : register(u49);
RWTexture2D<float4> signal : register(u50);  // in: light x the share that met, metres (-1: left out); out: packed
#include "./rt_lobe_material.hlsli"
Texture2D<unorm float4> specular_f0_guide : register(t35);  // dlaa_bridge.h Shared::specular_f0
#elif defined(NRD_FRONT_REFLECT_OCCLUSION)
Texture2D<float> guide_roughness : register(t14);
RWTexture2D<float4> reflection : register(u20);
RWTexture2D<float> specular_open : register(u96);
RWTexture2D<float> view_z : register(u97);
RWTexture2D<unorm float4> normal_roughness : register(u98);
RWTexture2D<float> signal : register(u99);
#elif defined(NRD_FRONT_AMBIENT)
RWTexture2D<unorm float> ambient : register(u1);
RWTexture2D<float> view_z : register(u51);
RWTexture2D<unorm float4> normal_roughness : register(u52);
RWTexture2D<float> signal : register(u53);
#endif
#if defined(NRD_FRONT_SUN) && defined(NRD_FRONT_AMBIENT)
// Both at once (R-876: rt_nrd_front_SUN_AMBIENT; RENODX_TW_TEST_NRD_OLD_FRONT: two): the AO's inputs beside the sun's,
// the same view depth and normal (Faster AO: its own), one dispatch.
RWTexture2D<unorm float> ambient : register(u1);
RWTexture2D<float> ambient_view_z : register(u51);
RWTexture2D<unorm float4> ambient_normal_roughness : register(u52);
RWTexture2D<float> ambient_signal : register(u53);
#endif

#if defined(NRD_FRONT_PAIR)
// Metres as REBLUR's compressed hit distance; 0 metres (none known) stays 0, which NRD fills from the pixels beside it
// (nrd_settings.hpp NrdResampledSettings, AREA_3X3).
float PairHit(float metres, float depth, float roughness) {
  return (metres > 0.f) ? REBLUR_FrontEnd_CompressHitDist(metres, depth, ReblurHitDistanceParameters(), roughness) : 0.f;
}

// Whether the w of the mirrors' motion is this frame's: a mirror shows something there.
bool PairMirrored(float stamp) { return stamp > 0.f && ((uint)stamp & 0xFFFFu) == (pair_flags >> PAIR_STAMP_SHIFT); }

// How far what the mirrors show beside a pixel is turned from what they show at it: a bumpy mirror throws two neighbours' rays apart, and the depth
// behind it jumps from frame to frame with nothing new there [NV: RTXPT PostProcess.hlsl:67-80; NRD README.md:636].
float PairNeighbourTurn(int2 neighbour, float3 normal) {
  neighbour = clamp(neighbour, 0, int2(pair_width, pair_height) - 1);
  return PairMirrored(pt_psr_motion[neighbour].w) ? 1.f - dot(normal, normalize(pt_psr_normal[neighbour].xyz)) : 0.02f;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= pair_width || id.y >= pair_height) return;
  const int2 pixel = int2(id.xy);
  const float4 position = positions[pixel];
  const bool pack = (pair_flags & PAIR_PACK) != 0u;
  // Water, bare metal, black texels: ReSTIR PT leaves light 0 and w 0 where the base colour is 0 (rt_pt_final.hlsl). That 0 must not mix
  // with the matte light beside it: metal's id, which the matte light's filter keeps apart (minMaterialForDiffuse 0) and the shine's does
  // not (2) [NV: NRD 8f54396 README.md:914 "useful to not mix diffuse between dielectrics (non-0 diffuse) and metals (0 diffuse)";
  // NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:59, NRDSample.cpp:550-551]. Without a shine to clean nothing of it needs the denoiser: beyond
  // its range [NV: README.md:880], as NRD_FRONT_BOUNCE leaves it out.
  const bool colourless = (pair_flags & PAIR_PATHS) != 0u && position.w > 0.f && bounce[pixel].w <= 0.f;
  if (position.w <= 0.f || (pack && colourless && (pair_flags & (PAIR_TORCHES | PAIR_PATHS_SHINE)) == 0u)) {
    if (pack) {
      view_z[pixel] = SKY_VIEW_Z;
      normal_roughness[pixel] = NRD_FrontEnd_PackNormalAndRoughness(float3(0.f, 1.f, 0.f), 1.f, 0.f);
    }
    pair_out_diffuse[pixel] = 0.f;
    pair_out_specular[pixel] = 0.f;
    return;
  }
  const bool added = ((pair_flags & (PAIR_TORCHES | PAIR_ADD)) == (PAIR_TORCHES | PAIR_ADD));  // [NV: ShadingHelpers.hlsli:141-156]
  float4 torch = added ? pair_diffuse[pixel] : 0.f;
  float4 shine = added ? pair_specular[pixel] : 0.f;
  float4 paths = 0.f;
  if ((pair_flags & PAIR_PATHS) != 0u) {
    paths = float4(bounce[pixel].rgb * pair_strength, hit_distance[pixel]);
    // One bad path must not take the torches' light with it: REBLUR's own guard takes the whole pixel [NV: FullSample
    // PT/FinalShading.hlsl:40-47 InvalidPixelGuard, before it adds: a channel not finite or below 0 is 0].
    paths.rgb = select(isfinite(paths.rgb), max(paths.rgb, 0.f), 0.f);
    if (!isfinite(paths.w)) paths.w = 0.f;
  }
  const bool torches = (pair_flags & PAIR_TORCHES) != 0u;
  TwPointLightSurface surface = (TwPointLightSurface)0;
  if (torches) surface = DiLightSurface(light_surface[pixel], position.xyz);
  float depth = dot(float4(position.xyz, 1.f), view_projection[3]);  // "linear view space Z", as the fronts below
  bool mirrored = false;  // the denoiser gets what a mirror shows here
  if ((pair_flags & PAIR_PATHS_SHINE) != 0u) {
    float3 paths_shine = reflection[pixel].rgb;
    paths_shine = select(isfinite(paths_shine), max(paths_shine, 0.f), 0.f);
    const float3 shine_colour = PairShineColour(torches, surface, specular_f0_guide[pixel].rgb);
    if ((pair_flags & PAIR_MIRRORS) != 0u) {
      const float4 seen_motion = pt_psr_motion[pixel];
      mirrored = PairMirrored(seen_motion.w);
      pt_psr_motion[pixel] = mirrored ? seen_motion : float4(render_motion[pixel].xyz, 0.f);  // the stamp stays: the pixels beside it ask for it (PairNeighbourTurn)
    }
    [branch] if (mirrored) {
      // The mirror's own colours beside the seen surface's, by how much of a metal it is [NV: FinalShading.hlsl:133-147, HelperFunctions.hlsli:62-71].
      const float3 own_matte = round(saturate(guide_albedo[pixel].rgb) * 255.f) / 255.f;  // as the paths took it (rt_rtxdi_pt_bridge.hlsli)
      const float3 own_f0 = LobeF0(specular_f0_guide[pixel].rgb);
      const float metalness = any(own_matte > 0.f) ? saturate(1.0417f * (dot(own_f0, float3(0.299f, 0.587f, 0.114f)) - 0.04f)) : 1.f;
      const uint seen_f0 = pt_psr_specular[pixel];
      const uint matte_packed = PairPackedColour(lerp(own_matte, PairSeenColour(pt_psr_albedo[pixel]), metalness));
      const uint f0_packed = PairPackedColour(max((seen_f0 != 0u) ? PairSeenColour(seen_f0) : own_f0, 0.01f));
      const float3 matte_colour = PairSeenColour(matte_packed);
      const float3 f0 = PairSeenColour(f0_packed);
      pt_psr_albedo[pixel] = matte_packed;
      pt_psr_specular[pixel] = f0_packed;
      const float3 view = normalize(sun[uint2(1, 0)].xyz - position.xyz);
      const uint way = pt_psr_light[pixel];
      float3 matte_share = 0.f;  // no way to a light: something seen by mirrors alone that glows, all shine [NV: FinalShading.hlsl:163-167]
      if (way != 0u) matte_share = PairMatteShare(normalize(pt_psr_normal[pixel].xyz), pt_psr_normal[pixel].w, matte_colour, f0, view, OctahedralDecode(way));
      // The light at the mirror itself stays what it was, over these colours. [OURS: the torches' shine too, which FullSample leaves out there
      // (:183, isFirstPassSpecular): its lights are shapes that the mirror's ray meets, these are points that no ray meets.]
      const float3 per_matte = select(matte_colour > 0.f, 1.f / max(matte_colour, 1e-4f), 0.f);
      torch.rgb *= own_matte * per_matte;
      paths.rgb = ((paths.rgb * own_matte) + (paths_shine * matte_share)) * per_matte;
      shine.rgb = ((shine.rgb * shine_colour) + (paths_shine * (1.f - matte_share))) / f0;
      depth = dot(float4(position.xyz - (mirrored_way[pixel] * view), 1.f), view_projection[3]);
    } else {
      shine.rgb += paths_shine / shine_colour;
    }
  }
  const float3 matte = paths.rgb + torch.rgb;
  // The paths' distance in both forms: their NRD builds store it compressed, the others (the unified mode's) in metres.
  const bool compressed = (pair_flags & PAIR_COMPRESSED) != 0u;
  const float paths_metres = compressed ? REBLUR_DecompressHitDist(paths.w, depth, ReblurHitDistanceParameters(), 1.f) : paths.w;
  if (!pack) {  // plain light and metres [NV: ShadingHelpers.hlsli:201-204, enableDenoiserInputPacking off]
    pair_out_diffuse[pixel] = float4(matte, (paths.w > 0.f) ? paths_metres : torch.w);  // one unknown: the other's (:148)
    pair_out_specular[pixel] = shine;
    return;
  }
  float4 guide_texel = GuidesHeld() ? guide_normals[pixel] : 0.f;
  if (colourless) guide_texel.a = METAL_MATERIAL;
  if (mirrored) guide_texel = float4(pt_psr_normal[pixel].xyz, 0.f);
  const float3 guide = guide_texel.xyz;
  // As wide as the torches' shine was shaded, whatever lobe the guides hold for the reflections [NV: NRD 8f54396
  // .agents/skills/nrd-integration-review/SKILL.md:146 "Match NRD guide roughness to the primary/PSR tracing BSDF"], its distance by the
  // same number [NV: :225 there; RTXDI FullSample ShadeSamples.hlsl:87-88, ShadingHelpers.hlsli:195]. Without torches the guides' own, never under the
  // lobes' narrowest: their 0 marks a mirror for the reflections' rays. Without guides 1: the slot reads 0 then. The paths' shine left by the
  // guides' lobe, and is the larger part beside a torch: theirs too [NV: RTXDI FullSample PT/FinalShading.hlsl:187, NrdIntegration.cpp:476-481].
  const bool squared_lobe = (pair_flags & PAIR_SQUARED_LOBE) != 0u;
  float roughness = GuidesHeld() ? max(saturate(mirrored ? pt_psr_normal[pixel].w : guide_roughness[pixel]), sqrt(ReflectAlphaOf(0.f, squared_lobe))) : 1.f;
  if ((pair_flags & (PAIR_TORCHES | PAIR_PATHS_SHINE)) == PAIR_TORCHES) {
    const float gloss = surface.channel_1.w;
    if (squared_lobe) {
      roughness = sqrt(ReflectAlphaOf(GlossRoughness(gloss), true));
    } else {
      roughness = GameShineRoughness(gloss, surface.model == TW_POINT_LIGHT_SKIN);
    }
  }
  view_z[pixel] = depth;
  normal_roughness[pixel] = NRD_FrontEnd_PackNormalAndRoughness((dot(guide, guide) > 0.5f) ? normalize(guide) : SurfaceNormal(pixel, position), roughness, NrdMaterialId(guide_texel.a));
  if ((pair_flags & PAIR_MIRRORS) != 0u) {
    float threshold_mix = 0.f;
    if (mirrored) {
      // [NV: RTXPT PostProcess.hlsl:82-99, :184-187]. Hers also goes into the roughness and the history's clamp (:190-192); ours into the
      // threshold alone until pictures of a moving bumpy mirror ask for more [OURS].
      const float3 normal = normalize(pt_psr_normal[pixel].xyz);
      const float turned = PairNeighbourTurn(pixel + int2(-1, 0), normal) + PairNeighbourTurn(pixel + int2(1, 0), normal)
                           + PairNeighbourTurn(pixel + int2(0, -1), normal) + PairNeighbourTurn(pixel + int2(0, 1), normal);
      threshold_mix = saturate((turned - 0.00002f) * 25.f);
    } else if (NrdMaterialId(guide_texel.a) == STRAND_MATERIAL) {
      // The texture takes the place of NRD's own for grass, leaves and cloth, so theirs stands in it [NV: REBLUR_TemporalAccumulation.cs.hlsl:223-231].
      const float pixel_size = 2.f * abs(depth) / ((float)pair_height * length(view_projection[1].xyz));
      threshold_mix = NRD_GetNormalizedStrandThickness(NRD_STRAND_METRES * ReblurHitDistanceParameters().x / REBLUR_HIT_DISTANCE_PARAMETERS.x, pixel_size);
    }
    pair_threshold_mix[pixel] = threshold_mix;
  }
  // The matte light's distance: the two mixed by the torch's share of the light, at most half [NV: NRD README.md:856-863
  // "COMBINED DENOISING OF DIRECT AND INDIRECT LIGHTING"]; one of them unknown: the other's [NV: ShadingHelpers.hlsli:148,
  // "lightDistance == 0"]. Both are compressed before they are mixed [NV: NRD .agents/skills/nrd-integration-review/SKILL.md:230;
  // README.md:333-344]: in metres a sky path's 65504 m would outweigh any torch.
  const float torch_hit = PairHit(torch.w, depth, 1.f);
  const float paths_hit = compressed ? paths.w : PairHit(paths.w, depth, 1.f);
  const float share = min(Luminance(torch.rgb) / max(Luminance(torch.rgb) + Luminance(paths.rgb), 1e-6f), 0.5f);
  const float hit = (torch_hit == 0.f) ? paths_hit : ((paths_hit == 0.f) ? torch_hit : lerp(paths_hit, torch_hit, share));
  // The shine's: the paths' where they have shine [NV: README.md:850], else the torch's own [NV: ShadingHelpers.hlsli:195].
  const float shine_hit = PairHit(((pair_flags & PAIR_PATHS_SHINE) != 0u && paths.w > 0.f) ? paths_metres : shine.w, depth, roughness);
  pair_out_diffuse[pixel] = REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(matte, hit, true);
  pair_out_specular[pixel] = REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(shine.rgb, shine_hit, true);
}
#else
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
#if defined(NRD_FRONT_BOUNCE)
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  // A checkerboard's light lies at (x >> 1, y), in and out; the depth, the normal and the motion are every pixel's [NV: NRD-Sample
  // a4f1be9 TraceOpaque.cs.hlsl:403-416, :729-737; NRDSettings.h:45-52].
  const uint field = bounce_guides >> 2u;
  const bool traced_texel = CheckerboardTraced(id.xy, field);
  const uint2 packed_id = CheckerboardPlace(id.xy, field);
  const int2 pixel = min(int2(id.xy * bounce_scale + bounce_scale / 2u), int2(width, height) - 1);
#if defined(NRD_BOUNCE_MOTION)
  const float4 moved = render_motion[pixel];
  bounce_motion[id.xy] = float4(moved.xy / (float)bounce_scale, moved.z, 0.f);
#endif
#else
  if (id.x >= width || id.y >= height) return;
  const int2 pixel = int2(id.xy);
#endif
#if defined(LATE_SURFACE)
  const LateSurface late = LateSurfaceAt(pixel);
  const float4 position = late.position;
#else
  const float4 position = positions[pixel];
#endif
  // With the game's environment each pixel is one signal's: its rays' light (share 1) or its occlusion. The other's lie
  // beyond the denoising range, neither denoised nor read by their neighbours [NV: NRD README.md:880]. The reflections'
  // own input says which: rt_path.hlsli ReflectPixel's hit distance -1 at a pixel without traced rays (R-2322 Y14: no
  // second texture read a pixel; the sky's pixels read nothing more).
#if defined(NRD_FRONT_REFLECT)
  // ReSTIR PT's paths brought the land's shine and the pair cleaned it: this request's rays never went there (rt_path.hlsli ReflectPixel, the same
  // question), so an older frame's light lies in `signal`.
  const bool in_paths = (lights_in_bounce & LIGHTS_SHINE_IN_PATHS) != 0u && specular_f0_guide[id.xy].a < 0.5f;
  float4 traced = 0.f;
  if (position.w > 0.f && !in_paths) traced = signal[id.xy];
  const bool left_out = in_paths || traced.a < 0.f;
#elif defined(NRD_FRONT_REFLECT_OCCLUSION)
  const bool left_out = reflection[id.xy].a > 0.f;
#elif defined(NRD_FRONT_BOUNCE) && !defined(CONTROL_PT_NRD_BLACK)  // the control: tests only
  // ReSTIR PT leaves light 0 and w 0 where the base colour is 0 (water, bare metal: rt_pt_final.hlsl), and rt_nrd_finish.hlsl leaves
  // such a pixel as it is. Beyond the denoising range its 0 does not reach its neighbours: NVIDIA's way for a pixel that needs no
  // denoising ("the data in such areas won't contribute to the final result") [NV: NRD 8f54396 README.md:880; RTXPT 303b408
  // PostProcess.hlsl:234-236, a pixel without data].
  const bool left_out = traced_texel && position.w > 0.f && bounce[packed_id].w <= 0.f;
#else
  static const bool left_out = false;
#endif
  if (position.w <= 0.f || left_out) {
    const float4 sky_normal_roughness = NRD_FrontEnd_PackNormalAndRoughness(float3(0.f, 1.f, 0.f), 1.f, 0.f);
    view_z[id.xy] = SKY_VIEW_Z;
    normal_roughness[id.xy] = sky_normal_roughness;
#if defined(NRD_FRONT_SUN)
    penumbra[id.xy] = NRD_FP16_MAX;
    translucency[id.xy] = 1.f;
#elif defined(NRD_FRONT_BOUNCE)
    if (traced_texel) signal[packed_id] = 0.f;
#if defined(NRD_SH)
    signal_direction[id.xy] = 0.f;
#endif
#else
    signal[id.xy] = 0.f;
#endif
#if defined(NRD_FRONT_SUN) && defined(NRD_FRONT_AMBIENT)
    ambient_view_z[id.xy] = SKY_VIEW_Z;
    ambient_normal_roughness[id.xy] = sky_normal_roughness;
    ambient_signal[id.xy] = 0.f;
#endif
    return;
  }
  // src: NRD.hlsli:20-21 (NRD 4.18), NRDDescs.h:49 (IN_VIEWZ): "linear view space Z", in the matrices' space. That is
  // ClipOf(position, view_projection).w (rt_camera.hlsli; row 3 is the forward axis nrd_d3d12.hpp Run makes the view's z),
  // not position.w: the camera distance (rt_positions.cs_5_0.hlsl), 1 / cos(off-axis angle) larger (x1.54 at a 16:9
  // corner with a 60-degree vertical FOV). Also REBLUR's hit distance compression's viewZ (NRD 8f54396 NRD.hlsli:574-579).
  // NRD_FRONT_DISTANCE_Z (test/tw_nrd_front's control only): the camera distance, as before X19.
#if defined(NRD_FRONT_DISTANCE_Z)
  const float depth = position.w;
#else
  const float depth = dot(float4(position.xyz, 1.f), view_projection[3]);
#endif
  view_z[id.xy] = depth;
#if defined(NRD_FRONT_LATE_BOUNCE)
  static const float4 guide_texel = 0.f;  // behind a rope the guides hold the ground
#elif defined(LATE_SURFACE)
  // The add-on writes the water into the guides before its request, with NRD's history alone; behind a rope they hold the ground.
  const float4 guide_texel = (late_layer != LATE_SOLID && GuidesHeld()) ? guide_normals[pixel] : 0.f;
#else
  const float4 guide_texel = GuidesHeld() ? guide_normals[pixel] : 0.f;
#endif
  const float3 guide = guide_texel.xyz;
#if defined(CONTROL_LATE_GROUND_NORMAL)  // tests: the ground's behind it, which must fail the bars
  const float3 normal = SurfaceNormal(pixel, positions[pixel]);
#elif defined(NRD_FRONT_LATE_BOUNCE)
  const float3 normal = LateBounceNormal(UnpackForwardSurface(late_material[pixel], late_drawn[pixel]), late);
#elif defined(LATE_SURFACE)
  const float3 normal = NrdNormal(guide, late.normal, sun[uint2(1, 0)].xyz - position.xyz);
#elif defined(NRD_FRONT_SUN) || defined(NRD_FRONT_AMBIENT)
  const float3 normal = NrdNormal(guide, SurfaceNormal(pixel, position), sun[uint2(1, 0)].xyz - position.xyz);
#else
  // By the pass's own camera (b2 for the Light Bounce, else b3).
  float3 normal = guide;
  if (dot(guide, guide) > 0.5f) {
    normal = normalize(guide);
  } else if (!FaceNormal(pixel, normal)) {
    normal = SurfaceNormalBy(pixel, int2(width, height), position, LoadNeighbours(pixel), view_projection, sun[uint2(1, 0)].xyz);
  }
#endif
#if defined(NRD_FRONT_REFLECT) || defined(NRD_FRONT_REFLECT_OCCLUSION)
  // The traced lobe's linear roughness, sqrt(alpha), not the G-buffer's: REBLUR took the default lobe's reflections for 2-3
  // times rougher, blurred sharp ones and kept them longer. The lobe's own for a mirror too, where its ray is the
  // mirror's [NV: NRD-Sample TraceOpaque.cs.hlsl:518, sandbox 515d0d5, hands the material's roughness, no delta of its own].
  const float roughness = TracedLobeRoughness(pixel, saturate(guide_roughness[pixel]));
#if defined(NRD_FRONT_REFLECT)
  // Light with NVIDIA's material in it (PATH_REFLECT_MATERIAL) goes in without it; rt_nrd_finish.hlsl puts it back.
  const float4 f0_texel = specular_f0_guide[pixel];
  if ((path_flags & PATH_REFLECT_MATERIAL) != 0u && f0_texel.a < 0.5f) {
    traced.rgb /= NrdReflectionFactor(guide_texel.xyz, sun[uint2(1, 0)].xyz - position.xyz, LobeF0(f0_texel.rgb), roughness * roughness);
  }
  const float reflect_hit = REBLUR_FrontEnd_CompressHitDist(traced.a, depth, ReblurHitDistanceParameters(), roughness);
  signal[id.xy] = REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(traced.rgb, reflect_hit, true);
#else
  // Without NRD_AMBIENT the rays were AMD's, min(t, range) / range (rt_path.hlsli nrd_occlusion): compressed here.
  const float open = specular_open[id.xy];
  signal[id.xy] = ((flags & NRD_AMBIENT) != 0u) ? 2.f * open : ReblurCompressed((open < 1.f) ? open : 1e30f, 1.f);
#endif
#else
  const float roughness = 1.f;
#endif
  const float4 packed_normal_roughness = NRD_FrontEnd_PackNormalAndRoughness(normal, roughness, NrdMaterialId(guide_texel.a));
  normal_roughness[id.xy] = packed_normal_roughness;
#if defined(NRD_FRONT_SUN) && defined(NRD_FRONT_AMBIENT)
  ambient_view_z[id.xy] = depth;
  ambient_normal_roughness[id.xy] = ((path_flags & PATH_AO_OPEN_SHARE) != 0u) ? NRD_FrontEnd_PackNormalAndRoughness(SurfaceNormal(pixel, position), roughness, 0.f)
                                                                              : packed_normal_roughness;
  if ((path_flags & PATH_AO_SIGNAL) == 0u) ambient_signal[id.xy] = 2.f * ambient[id.xy];
#endif
#if defined(NRD_FRONT_SUN)
  const float2 ray = sun_rays[id.xy];
  // A share without a distance came through smoke alone: lit, the share its translucency [NV: NRD-Sample TraceOpaque.cs.hlsl:
  // 491-514, the miss is added to the distance]. 0 without one stays a side turned away, which SIGMA leaves out of its
  // neighbours' blur. Leaves and cloth keep their distance: their edges need a width (rt_sun.hlsli SunRay, OP-285; R-2749).
#if defined(CONTROL_SMOKE_DISTANCE_0)  // tests only
  const bool open = ray.x >= LIT_FROM;
#else
  const bool open = ray.x >= LIT_FROM || (ray.x > 0.f && !(ray.y > 0.f));
#endif
  const float occluder = open ? NRD_FP16_MAX : ray.y;
  penumbra[id.xy] = SIGMA_FrontEnd_PackPenumbra(occluder, sun_cone);
  // The light that came through, with its colour [NV: NRD.hlsli SIGMA_FrontEnd_PackTranslucency's float3; NRD-Sample
  // Composition.cs.hlsl:58-66 multiplies the sun by the denoised yzw].
  translucency[id.xy] = SIGMA_FrontEnd_PackTranslucency(occluder, ((path_flags & PATH_TINT) != 0u) ? ray.x * (1.f - tint[id.xy].rgb) : ray.x);
#elif defined(NRD_FRONT_BOUNCE)
  // The sky's part rides in it, as NRD-Sample's misses [OFFICIAL: NRD-Sample RaytracingShared.hlsli:337-339,
  // TraceOpaque.cs.hlsl:265, :354-355, :845].
  if (!traced_texel) return;
  const float bounce_hit = ((bounce_guides & 2u) != 0u) ? hit_distance[packed_id]
                                                        : REBLUR_FrontEnd_CompressHitDist(hit_distance[packed_id], depth, ReblurHitDistanceParameters(), 1.f);
#if defined(NRD_SH)
  float4 packed_direction;
  signal[id.xy] = REBLUR_FrontEnd_PackSh(bounce[id.xy].rgb, bounce_hit, signal_direction[id.xy].xyz, packed_direction, true);
  signal_direction[id.xy] = packed_direction;
#else
  signal[packed_id] = REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(bounce[packed_id].rgb, bounce_hit, true);
#endif
#elif defined(NRD_FRONT_LATE_BOUNCE)
  signal[id.xy] = REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(signal[id.xy].rgb, signal[id.xy].a, true);
#elif defined(NRD_FRONT_AMBIENT)
  // With NRD Hit Distance AO (rt_trace_ao_hit, the default where the add-on sets the bit) NRD's own, each ray's compressed
  // hit distance averaged [NV: NRD 8f54396 NRD.hlsli:28-41, README.md:333-373]; without it twice rt_trace's open share (a
  // ray that met something 0, a miss 2), ATN 11-22's `[OURS]` (Faster AO, older add-ons: rt_trace.cs_6_5.hlsl).
  if ((path_flags & PATH_AO_SIGNAL) == 0u) signal[id.xy] = 2.f * ambient[id.xy];
#endif
}
#endif
