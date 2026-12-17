/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's scene (dlaa_helper/rt_d3d12.hpp; D3D12): the TLAS, each geometry's record (its instance's
// InstanceID plus the geometry's index: static meshes one each, the frame's units one per draw), the leaves' UVs and
// opacity masks, every triangle's normal; traversal with the leaves' alpha test, and the passes' shared helpers. With
// DXR 1.2 (shader model 6.9) the leaves' opacity micromaps answer most of a leaf in hardware.
// World units: metres, y up.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_HLSLI_

RaytracingAccelerationStructure scene : register(t0);
RaytracingAccelerationStructure smoke_scene : register(t15);  // the smoke alone (SMOKE_MET: built)
Texture2D<float4> positions : register(t1);  // world position, its distance from the camera (rt_positions; 0: sky)
Texture2D<float4> sun : register(t2);        // [0] toward the sun (w 1: valid), [1] the camera
// Per record: UV offset in uv_pool, normal offset in normal_pool, atlas slice | flags << 16, the alpha threshold (asfloat).
Buffer<uint4> records : register(t3);
Buffer<uint> uv_pool : register(t4);      // per vertex (three per triangle): the UV as two halves
Buffer<uint> normal_pool : register(t5);  // per triangle: its normal, octahedral, two 16-bit snorms
Texture2DArray<float> alpha_atlas : register(t6);
SamplerState alpha_sampler : register(s0);  // linear, wrapping

// Leaf Shadow Filtering (R-1930, d_r1930_1216.md): ray cones pick the alpha atlas's mip (512 down to 16) at each alpha
// test. CONTROL_RAY_CONES_OFF (a lab arm, gate H0): the parent's alpha test, pool, samplers and Settings, the cone
// arguments present and unused. MUTANT_CONE_ONE_SITE (H0's control, with it): the lookup compiled, only the sun rays'
// cone not zero.
#if !defined(CONTROL_RAY_CONES_OFF) || defined(MUTANT_CONE_ONE_SITE)
#define RAY_CONES
// Per triangle, at its UV entries' index: its map from an in-plane object-space step to a UV step (UV per metre), gU
// then gV as six halves, the first in each word's low half (JACOBIAN_ORDER: gU.xy, gU.z gV.x, gV.yz). The next SRV after
// U6f's t18-t26 (rt_d3d12.hpp binds it: R-1930 file 6, after U6f and U9n).
Buffer<uint> jacobian_pool : register(t27);
SamplerState alpha_aniso16_sampler : register(s1);  // anisotropic 16x, wrapping: the High step
SamplerState alpha_aniso4_sampler : register(s2);   // anisotropic 4x, wrapping: the Medium step
#endif

cbuffer Settings : register(b0) {
  uint frame;
  uint flags;  // SUN_SHADOWS, AMBIENT_OCCLUSION
  float ambient_range;
  uint ambient_rays;
  uint width;
  uint height;
  float sun_cone;     // tan of the sun's angular radius for soft shadows (0: hard)
  uint shadow_rays;   // rays a pixel toward the sun and each light (v18; Ray Tracing at Output Resolution)
  float light_size;   // the local lights' radius in metres for soft shadows under Ray Reconstruction (v18; 0: hard)
  float grass_shadow_range;  // Grass Shadow Range (v18): rays from pixels farther (view depth, metres) pass grass; 0: none
  uint light_tile_row;       // the light mask's tiles' first row (v31, rt_lights; 0: none)
#if defined(NOISE_SEED_TERM)
  uint noise_seed;  // a harness seed (lab builds: rt_d3d12.hpp RENODX_TW_NOISE_SEED; 0: the game's noise): InterleavedGradientNoise's term
#else
  uint settings_padding;
#endif
#if defined(RAY_CONES)
  float cone_pixel_spread;   // alpha_g: the dispatch grid's pixel spread angle, radians (whole angle)
  float cone_bias_scale;     // exp2(LOD bias + the grid's term), d_r1930_1216.md 3.3 step 3; 0: the filtering off
  float cone_spread_factor;  // f of Remix's spread at a scatter (rtx.indirectRaySpreadAngleFactor, 0.05)
  uint cone_step;            // CONE_LOW, 4 (Medium) or CONE_HIGH
#endif
};

#if defined(NOISE_SEED_TERM)
static const float NOISE_SEED_SLOPE = 1.f / 128.f;  // a seed's IGN tilt: at most half this many cycles a pixel each way (igs_spec.md)
#endif

static const uint SUN_SHADOWS = 1u;
static const uint AMBIENT_OCCLUSION = 2u;
static const uint AMBIENT_QUARTER = 4u;  // one pixel of each 2 x 2 block traces (another each frame) for the block
static const uint LOCAL_LIGHTS = 8u;     // the local lights' shadows (rt_trace.cs_6_5.hlsl)
static const uint LEAF_LIGHT = 16u;      // leaves let a share of the sun through (rt_trace.cs_6_5.hlsl)
static const uint RECONSTRUCTED = 256u;  // Ray Reconstruction denoises the frame (dlaa_bridge.h RT_RECONSTRUCTED)
static const uint FOG_LIGHTS = 512u;     // the local lights' light in the fog too (rt_fog.cs_6_5.hlsl; v18)
// Fast Leaf Shadows (v18, dlaa_bridge.h RT_FAST_LEAVES): the rays toward the sun, the ambient's and the lights' take
// micromapped leaves' unknown states as known (no alpha tests for them: SceneRayFlags).
static const uint FAST_LEAVES = 8192u;
// The leaves have their opacity micromaps (dlaa_bridge.h RT_MICROMAPS, the player's Opacity Micromaps (Leaves), while the
// helper bakes them: rt_d3d12.hpp leaf_micromaps_); without, CULL_NON_OPAQUE culls every leaf whole (TRACE_SURFACE).
static const uint LEAF_MICROMAPS = 128u;
// Importance-Sampled Torch Shadows (v18, dlaa_bridge.h RT_LIGHT_IMPORTANCE): rt_lights traces a few lights a pixel, picked
// by what they give it (ReSTIR's candidates), the others keep their bits.
static const uint LIGHT_IMPORTANCE = 16384u;
static const uint LIGHT_STEADY = 268435456u;  // Steady Torch Shadows (dlaa_bridge.h RT_LIGHT_STEADY): rt_lights traces every reached light, hard (108 on)
#if defined(TORCHES_IN_BOUNCE)
// Torch and Fire Light in the Light Bounce (helper111, dlaa_bridge.h RT_LIGHTS_IN_BOUNCE): the first BOUNCE_LIGHTS lights
// go dark in rt_lights' bits, untraced; the paths' ReSTIR GI reservoir brings their light (rt_path.hlsli).
static const uint LIGHTS_IN_BOUNCE = 536870912u;
static const uint BOUNCE_LIGHTS = 32u;
// With LIGHTS_IN_BOUNCE, Torch and Fire Shadows from the Light Bounce (dlaa_bridge.h RT_LIGHT_RATIO): rt_lights writes each
// pixel's word as the last bounce's shadow ratio (rt_bounce's NRD_BOUNCE has this value in its own word).
static const uint LIGHT_RATIO = 4194304u;
#endif
static const uint NRD_SUN = 2097152u;      // RT_NRD: rt_trace's soft shadows for NRD (rt_nrd_front.hlsl)
static const uint NRD_BOUNCE = 4194304u;   // rt_bounce: its hit distance for NRD
static const uint NRD_AMBIENT = 8388608u;  // rt_trace: the ambient as traced for NRD, no history
// Under NRD_SUN the grass ray's blocker distance (rt_d3d12.hpp sets these in bits the trace's flags never carry otherwise):
// GRASS_BLOCKER_FIRST, Grass Shadow Fix (R-876 fix 1b, the default: off with dlaa_bridge.h RT_SCENE_GRASS_NEAREST_BLOCKER),
// from the first passing blade the grass ray met; TEST_GRASS_BLOCKER_CAP (RENODX_TW_TEST_GRASS_BLOCKER_CAP, a test arm),
// from NearestBlocker over at most GRASS_BLOCKER_CANDIDATES blades (fix 1a); neither, from NearestBlocker.
static const uint TEST_GRASS_BLOCKER_CAP = 16777216u;
static const uint GRASS_BLOCKER_FIRST = 134217728u;
// REBLUR's hit distance parameters (A, B, C) as nrd::ReblurHitDistanceParameters' defaults [OFFICIAL: NRD
// Include/NRDSettings.h:221-231]: both ends of the pair must equal them, this constant (the Light Bounce's writers'
// clamp, the NRD front's decode) and rt_d3d12.hpp's `ReblurSettings reblur = {}`; a non-default REBLUR setting would
// split the writers' clamp from REBLUR's decode (D-25).
static const float3 REBLUR_HIT_DISTANCE_PARAMETERS = float3(3.f, 0.1f, 20.f);
// REBLUR's hit distance normalization at roughness 1 (A + |viewZ| B; C drops out there) [OFFICIAL: NRD
// NRD.hlsli:588-602], at `position` seen through `view_row` (the caller's camera row 3: viewZ). Static: a library
// (rt_path_ser.lib_6_9) emits its external functions unused too, which moved its bytes in builds without the clamp.
static float ReblurHitNormalization(float3 position, float4 view_row) {
  return REBLUR_HIT_DISTANCE_PARAMETERS.x
         + abs(dot(float4(position, 1.f), view_row)) * REBLUR_HIT_DISTANCE_PARAMETERS.y;
}
static const uint SMOKE_MET = 262144u;  // Smoke Shadows' particles are in the scene (the helper: their instance built)
// Banners Without Self-Shadows (v29, dlaa_bridge.h RT_SHEETS_UNSELFED): cloth and sails don't shade themselves (rt_trace.cs_6_5.hlsl).
static const uint SHEETS_UNSELFED = 67108864u;
// Smoke Shadow Quality (dlaa_bridge.h RT_SMOKE_QUALITY_SHIFT, two bits): the particles a sun ray counts.
static const uint SMOKE_QUALITY_SHIFT = 19u;
static const uint RECORD_MASKED = 1u;  // flags: alpha-tested (leaves)
static const uint RECORD_THIN = 2u;    // cloth and sails
static const uint RECORD_SMOKE = 4u;   // smoke (Smoke Shadows): dims the sun's rays, blocks none
static const uint RECORD_GRASS = 8u;   // grass and units' cut-outs (with RECORD_MASKED): block the sun's rays (no light through them)
static const uint RECORD_LEAF = 16u;   // a leaves' mesh (its instances LEAF_INSTANCE), not a swaying copy
// The share of the sun a leaf lets through (Light Through Leaves; thin leaves pass about a quarter, each one met).
static const float LEAF_TRANSMITTANCE = 0.25f;
static const float THIN_TRANSMITTANCE = 0.35f;  // cloth and sails

// Torch Light in Path-Traced GI's builds (PATH_REGIR: build.ps1 with its RTXDI copy): NVIDIA's RTXDI-Library ReGIR
// parameters (rt_rtxdi_bridge.hlsli) after the lights, and the torch light rt_lights found at each render pixel.
#if defined(PATH_REGIR)
#define RTXDI_REGIR_MODE RTXDI_REGIR_ONION
#include "Rtxdi/ReGIR/ReGIRParameters.h"
// rgb: the listed lights' light there (LightArriving x their bits); a: 1 where the tile listed every light reaching it.
RWTexture2D<float4> torch_irradiance : register(u75);
#endif

// The local lights (bridge v9; their colours v11, for the paths; up to 128 v31, the paths and the fog the first 32):
// world position and reach (metres), their count.
cbuffer Lights : register(b4) {
  float4 lights[128];
  uint light_count;
  float4 light_colours[128];  // rgb
  uint4 light_previous[8];    // each light's place in the last trace's list, a byte each (255: new)
  uint4 light_kinds[8];       // each light's falloff, a byte each (bridge v32 RT_LIGHT_*: 0 smooth, 1 linear)
#if defined(PATH_REGIR)
  ReGIR_Parameters regir;  // a paths request's onion around the camera (rt_d3d12.hpp REGIR_OFFSET)
#endif
};

static const uint LIGHT_LINEAR = 1u;  // dlaa_bridge.h RT_LIGHT_LINEAR

// Whether light `index` falls off linearly, 1 - distance / reach, as the game's shader that drew it; else squared (smooth;
// an older addon's lights all). Each site picks between its linear form and its smooth one written as before the kinds, so
// the compiler orders the smooth lights' products as it did and their bytes stay.
bool LightLinear(uint index) {
  // Its byte (selected, not indexed).
  const uint4 words = light_kinds[index >> 4u];
  const uint lane = (index >> 2u) & 3u;
  const uint kind = (((lane == 0u) ? words.x : (lane == 1u) ? words.y : (lane == 2u) ? words.z : words.w)
                     >> ((index & 3u) * 8u))
                    & 0xFFu;
  return kind == LIGHT_LINEAR;
}

// Where the rays toward a local light stop before it (metres; at most half the way): its lamp, torch or fire's wood.
static const float LIGHT_CLEARANCE = 0.5f;
// ours: the nearest a light's point may be to a ray's origin and still get a ray (metres; nearer, or a NaN distance, the ray
// has no direction): rt_lights' reach test leaves such a light its bit and DiVisible reads it visible, one value for both.
static const float LIGHT_RAY_FLOOR = 1.0003098e-3f;

float Luminance(float3 color) {
  return dot(color, float3(0.2126f, 0.7152f, 0.0722f));
}

// The sun texture's texel holding the game's sun colour at its diffuse scale (rt_sun.cs_5_0.hlsl, rt_core.hpp WriteSun; w 0:
// none). Its w: the scale the game's light shaders give the local lights' colours in their diffuse light, where the addon
// sends them unscaled (Attila's, Rome II's, Thrones': x 0.004 with g_hdr_on, as the sun's; 1 where its host scaled them,
// rt_core.hpp Host::local_light_scale).
static const uint SUN_LIGHT_TEXEL = 2u;

// What local light `index` gives a surface at `surface` facing `normal` (its colour at the game's diffuse scale, its
// shader's falloff (LightLinear), its angle; 0 out of reach or behind), its direction and distance. Unscaled, the paths'
// torch light in Attila came out 250 times the game's (walls blown out white, ATN's debug44).
float3 LightArriving(uint index, float3 surface, float3 normal, out float3 direction, out float light_distance) {
  const float3 to_light = lights[index].xyz - surface;
  light_distance = length(to_light);
  direction = to_light / max(light_distance, 1e-6f);
  if (light_distance >= lights[index].w || light_distance <= 1e-3f) return 0.f;
  const float n_dot_l = dot(normal, direction);
  if (n_dot_l <= 0.f) return 0.f;
  const float falloff = 1.f - light_distance / lights[index].w;
  const float diffuse_scale = sun[uint2(SUN_LIGHT_TEXEL, 0)].w;
  if (LightLinear(index)) {
    return max(light_colours[index].rgb, 0.f) * (falloff * n_dot_l) * ((diffuse_scale > 0.f) ? diffuse_scale : 1.f);
  }
  return max(light_colours[index].rgb, 0.f) * (falloff * falloff * n_dot_l) * ((diffuse_scale > 0.f) ? diffuse_scale : 1.f);
}


#if defined(OPACITY_MICROMAPS)
#define SCENE_QUERY(query_flags) RayQuery<(query_flags), RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS>
#else
#define SCENE_QUERY(query_flags) RayQuery<(query_flags)>
#endif

float2 UnpackUv(uint packed) {
  return f16tof32(uint2(packed, packed >> 16));
}

// The runtime ray flags of Occluded and TRACE_NEAREST (the sun's, the ambient's and the lights' rays): with Fast Leaf
// Shadows 2-state micromaps (their unknown states opaque or transparent as they lean: no candidates from them).
static uint scene_ray_flags = RAY_FLAG_NONE;

void SceneRayFlags() {
#if defined(OPACITY_MICROMAPS)
  if ((flags & FAST_LEAVES) != 0u) scene_ray_flags = RAY_FLAG_FORCE_OMM_2_STATE;
#endif
}

// A ray's cone (d_r1930_1216.md 3.1): its width in metres at the ray's origin and its whole spread angle in radians; at
// a candidate t along the ray it is cone.x + cone.y * t wide [NV: RTXPT TexLODHelpers.hlsli:89-94]. Every function and
// macro that alpha-tests takes one, so no ray's cone can leak into another's. NO_CONE: the reference tracer's rays,
// which read mip 0 always (3.1 row 10). A function takes it through CONE_PARAMETER, a call passes it through
// CONE_ARGUMENT (each with its leading comma), and its locals live under RAY_CONES: the control arm compiles all of them
// out with the lookup, as unused cone parameters still moved DXC 1.9.2609's dx.op declarations and phi order, and so
// the parent's bytes (H0).
#if defined(RAY_CONES)
#define CONE_PARAMETER , float2 cone
#define CONE_ARGUMENT(cone) , (cone)
static const float2 NO_CONE = float2(0.f, 0.f);

// The cone of the pixel whose surface lies `camera_distance` metres from the camera (3.1 row 1): (alpha_g d, alpha_g)
// [paper: Akenine-Moller et al., Ray Tracing Gems ch. 20, eq. 30 and 35; NV: RTXPT PathTracerSample.hlsl:92-93].
float2 PixelCone(float camera_distance) {
#if defined(MUTANT_CONE_ONE_SITE)
  return NO_CONE;  // H0's control: the sun ray's site alone (rt_sun.hlsli SunRay)
#else
  return cone_pixel_spread * float2(camera_distance, 1.f);
#endif
}

// The spread after a scatter whose sampled direction has the solid-angle pdf `pdf` (3.1 row 4): Remix's rule, a floor of
// f times the apex angle of the cone whose solid angle is 1 / pdf [NV: Remix integrator.slangh:90-121, :150], in whole
// angles (Remix stores half angles: both double). A delta lobe keeps its spread and does not take this. The paper's
// curvature term is 0 until the scene has smooth vertex normals (3.4).
#if defined(MUTANT_CONE_HALF)
static const float CONE_LOBE_WHOLE = 1.f;  // V-K's mutant: the lobe term left a half angle
#else
static const float CONE_LOBE_WHOLE = 2.f;
#endif
float ConeSpread(float spread, float pdf) {
#if defined(MUTANT_CONE_ONE_SITE)
  return spread;
#else
  return max(spread, CONE_LOBE_WHOLE * cone_spread_factor * 2.f * asin(sqrt(saturate(1.f / (4.f * 3.14159265f * pdf)))));
#endif
}

// cone_step: Low, isotropic (one trilinear read); else its sampler's MaxAnisotropy: 4 Medium, 16 High.
static const uint CONE_LOW = 0u;
static const uint CONE_HIGH = 16u;
static const float ATLAS_TEXELS = 512.f;  // the atlas's mip 0 width and height (rt_core.hpp)
// The atlas's last mip, 16 x 16: RTXPT's floor, "limit the max MIP to 16x16" [NV: RTXPT TextureSampler.hlsli:129-130].
// The atlas stores mips 0-5; with one mip the host sends cone_bias_scale 0.
static const float ATLAS_LAST_MIP = 5.f;

// RTXPT's log2 that gives no inf or NaN: its argument clamped to FLT_MIN..FLT_MAX [NV: RTXPT TexLODHelpers.hlsli:43-44].
float SafeLog2(float x) {
  return log2(clamp(x, 1.17549435e-38f, 3.40282347e38f));
}

float3 OctahedralDecode(uint packed);  // with its encoder below

// AlphaPasses' inputs of the cone's lookup, the list with its leading comma: the candidate's t, the ray's direction, the
// instance's world-to-object matrix and the ray's cone (the control arm has none: the old AlphaPasses).
#define CONE_INPUT_PARAMETERS , float ray_t, float3 direction, float3x3 world_to_object, float2 cone
#define CONE_INPUTS(ray_t, direction, world_to_object, cone) , (ray_t), (direction), (world_to_object), (cone)
#else
#define CONE_PARAMETER
#define CONE_ARGUMENT(cone)
#define CONE_INPUT_PARAMETERS
#define CONE_INPUTS(ray_t, direction, world_to_object, cone)
#endif

#if defined(CONE_DUMP)
// R-1930's lab dump (d_r1930_1216.md A1-4, bars V-L; defined by rt_probe's PROBE_CONE_DUMP alone, never in a player's
// build): the alpha lookup's values at the masked candidate it tested last, before any clamp. cone_dump_lod: x the LOD it
// asks for (Low: before the clamp; Medium / High: the D3D anisotropic LOD of its gradients), y the alpha it read, z its
// step (asuint; CONE_STEP_OFF: mip 0's line), w 1 when the triangle's map was zero (asuint). cone_dump_gradients:
// gx.xy, gy.xy as passed to SampleGrad (raw bits: a NaN stays a NaN).
static const uint CONE_STEP_OFF = 0xFFFFu;
static float4 cone_dump_lod;
static float4 cone_dump_gradients;
#endif

// Whether a candidate (a leaf) is solid where the ray meets it (alpha >= the record's cutoff: the micromaps' bake takes the
// same rule, rt_d3d12.hpp BakeCutoff); smoke never is (its UVs are no atlas's: SmokeTransmittance reads them). With Leaf
// Shadow Filtering the ray's cone picks the atlas's mip there, as Remix's alpha test reads through the cone's gradients
// (d_r1930_1216.md 3.3) [NV: Remix surface_interaction.slangh:744-770, utility\texture.slangh:26-40]; `ray_t`,
// `direction` and `world_to_object` are the candidate's (CANDIDATE_PASSES). Mip 0 as before: off (cone_bias_scale 0),
// NO_CONE, or a triangle whose map is zero (degenerate, or one UV at all three corners; +-0 halves: tested by value).
bool AlphaPasses(uint record_index, uint primitive, float2 barycentrics CONE_INPUT_PARAMETERS) {
  const uint4 record = records[record_index];
  if (((record.z >> 16) & RECORD_SMOKE) != 0u) return false;
  if (((record.z >> 16) & RECORD_MASKED) == 0u) return true;
  const uint first = record.x + primitive * 3u;
  const float2 uv = UnpackUv(uv_pool[first]) * (1.f - barycentrics.x - barycentrics.y)
                    + UnpackUv(uv_pool[first + 1u]) * barycentrics.x + UnpackUv(uv_pool[first + 2u]) * barycentrics.y;
#if defined(CONE_DUMP)
  cone_dump_lod.w = asfloat(0u);
#endif
#if defined(RAY_CONES)
  const float3 uvw = float3(uv, (float)(record.z & 0xFFFFu));
  // MUTANT_CONE_OFF_PAYS (NS-off's control): off runs the step's work, its zero scale reading mip 0.
#if defined(MUTANT_CONE_OFF_PAYS)
  if (any(cone != 0.f)) {
#else
  if (cone_bias_scale > 0.f && any(cone != 0.f)) {
#endif
#if defined(MUTANT_JAC_SHIFT)
    // V-J's mutant: the next entry.
    const uint3 words = uint3(jacobian_pool[first + 1u], jacobian_pool[first + 2u], jacobian_pool[first + 3u]);
#else
    const uint3 words = uint3(jacobian_pool[first], jacobian_pool[first + 1u], jacobian_pool[first + 2u]);
#endif
    const bool zero_map = ((words.x | words.y | words.z) & 0x7FFF7FFFu) == 0u;
#if defined(CONE_DUMP)
    cone_dump_lod.w = asfloat(zero_map ? 1u : 0u);
#endif
    // MUTANT_CONE_NAN (V-L's): the zero map takes the step too, its Delta a NaN.
#if !defined(MUTANT_CONE_NAN)
    if (!zero_map) {
#endif
#if defined(MUTANT_CONE_NO_SCALE)
      // V-J's mutant: the instance's matrix left out.
      world_to_object = float3x3(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f);
#endif
      const float3 g_u = float3(UnpackUv(words.x), f16tof32(words.y));
      const float3 g_v = float3(f16tof32(words.y >> 16), UnpackUv(words.z));
      // The face normal in world space by the inverse transpose (non-uniform instance scale).
      const float3 n_w = normalize(mul(OctahedralDecode(normal_pool[record.y + primitive]), world_to_object));
#if defined(MUTANT_CONE_WIDTH0)
      float s = cone.x + cone.y * ray_t;  // V-L's mutant: no bias
#else
      float s = (cone.x + cone.y * ray_t) * cone_bias_scale;
#endif
#if defined(MUTANT_CONE_BIAS_P2)
      s *= 4.f;  // + 2 LOD (W1, C1, F2)
#elif defined(MUTANT_CONE_FRAME)
      s *= exp2((frame & 1u) * 0.25f);  // D's mutant: a time term
#elif defined(MUTANT_CONE_BREATHE)
      s *= exp2(0.5f * sin(6.2831853f * frame / 16.f));  // F2's mutant
#endif
      float alpha;
      if (cone_step == CONE_LOW) {
        // 3.3 step 5, RTXPT's isotropic LOD with moreDetailOnSlopes [NV: RTXPT TexLODHelpers.hlsli:129-161,
        // PathTracerBridgeDonut.hlsli:68-88]: Delta from the map in world space, its part along the normal removed
        // (under non-uniform scale transpose(M) g leaves the triangle's plane) [paper: Akenine-Moller et al. 2021, JCGT
        // 10(1), eq. 2].
        float3 g_u_w = mul(g_u, world_to_object);
        float3 g_v_w = mul(g_v, world_to_object);
        g_u_w -= n_w * dot(n_w, g_u_w);
        g_v_w -= n_w * dot(n_w, g_v_w);
#if defined(MUTANT_CONE_NAN)
        const float delta = zero_map ? asfloat(0x7FC00000u)
                                     : 0.5f * SafeLog2(ATLAS_TEXELS * ATLAS_TEXELS * length(cross(g_u_w, g_v_w)));
#else
        const float delta = 0.5f * SafeLog2(ATLAS_TEXELS * ATLAS_TEXELS * length(cross(g_u_w, g_v_w)));
#endif
        const float lod = delta + SafeLog2(s / sqrt(abs(dot(n_w, direction))));
        alpha = alpha_atlas.SampleLevel(alpha_sampler, uvw, clamp(lod, 0.f, ATLAS_LAST_MIP));
#if defined(CONE_DUMP)
        cone_dump_lod.xyz = float3(lod, alpha, asfloat(CONE_LOW));
        cone_dump_gradients = 0.f;
#endif
      } else {
        // 3.3 step 4: the cone cut by the triangle's plane, its ellipse's axes [paper: Akenine-Moller et al. 2021,
        // Listing 1; NV: Remix surface_interaction.slangh:85-92, RTXPT TexLODHelpers.hlsli:242-273], as UV steps
        // through the map; each step's sampler applies its own anisotropy limit.
        float3 a0 = direction - dot(n_w, direction) * n_w;
        // [OURS-9] Head-on the listing's 1e-4 clamp shrinks this axis toward 0 (mip 0 at any width): an in-plane unit
        // axis instead.
        if (dot(a0, a0) < 1e-8f) {
          a0 = normalize(cross(n_w, (abs(n_w.y) < 0.9f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f)));
        }
        a0 *= s / max(1e-4f, length(a0 - dot(direction, a0) * direction));
        float3 a1 = cross(n_w, a0);
        a1 *= s / max(1e-4f, length(a1 - dot(direction, a1) * direction));
        const float3 a0_object = mul(world_to_object, a0);
        const float3 a1_object = mul(world_to_object, a1);
        const float2 gx = float2(dot(g_u, a0_object), dot(g_v, a0_object));
        const float2 gy = float2(dot(g_u, a1_object), dot(g_v, a1_object));
        if (cone_step == CONE_HIGH) {
          alpha = alpha_atlas.SampleGrad(alpha_aniso16_sampler, uvw, gx, gy);
        } else {
          alpha = alpha_atlas.SampleGrad(alpha_aniso4_sampler, uvw, gx, gy);
        }
#if defined(CONE_DUMP)
        // D3D's anisotropic LOD of the pair [D3D11.3 functional spec 7.18.11, ComputeAnisotropicLOD]: the sampler's own.
        const float2 texels_x = gx * ATLAS_TEXELS;
        const float2 texels_y = gy * ATLAS_TEXELS;
        const float major_squared = max(dot(texels_x, texels_x), dot(texels_y, texels_y));
        const float area = abs(texels_x.x * texels_y.y - texels_x.y * texels_y.x);
        const float minor = (major_squared > area * cone_step)  ? sqrt(major_squared) / cone_step
                            : (major_squared > 0.f)             ? area * rsqrt(major_squared)
                                                                : 0.f;
        cone_dump_lod.xyz = float3(log2(minor), alpha, asfloat(cone_step));
        cone_dump_gradients = float4(gx, gy);
#endif
      }
      return alpha >= asfloat(record.w);
#if !defined(MUTANT_CONE_NAN)
    }
#endif
  }
#endif
#if defined(CONE_DUMP)
  const float alpha = alpha_atlas.SampleLevel(alpha_sampler, float3(uv, (float)(record.z & 0xFFFFu)), 0.f);
  cone_dump_lod.xyz = float3(0.f, alpha, asfloat(CONE_STEP_OFF));
  cone_dump_gradients = 0.f;
  return alpha >= asfloat(record.w);
#else  // the players' line, token for token (their kernels' bytes stay)
  return alpha_atlas.SampleLevel(alpha_sampler, float3(uv, (float)(record.z & 0xFFFFu)), 0.f) >= asfloat(record.w);
#endif
}

// A query's candidate and the ray's cone as AlphaPasses' CONE_INPUTS.
#define CANDIDATE_CONE_INPUTS(query, cone)                                                                    \
  CONE_INPUTS((query).CandidateTriangleRayT(), (query).WorldRayDirection(),                                   \
              (float3x3)(query).CandidateWorldToObject3x4(), cone)
#define CANDIDATE_PASSES(query, cone)                                                                            \
  AlphaPasses((query).CandidateInstanceID() + (query).CandidateGeometryIndex(), (query).CandidatePrimitiveIndex(), \
              (query).CandidateTriangleBarycentrics() CANDIDATE_CONE_INPUTS(query, cone))

// Alpha-tested surfaces a ray toward a light meets at most before it counts as blocked (dense grass at a grazing angle:
// each ray's cost bounded). Still so in Occluded, TRACE_NEAREST, the smoke's cards and their callers outside the trace
// pass (NearestBlocker stops there too, with the nearest pass so far); the trace pass's sun, ambient and Light Through
// Leaves rays (OCCLUDED_REACHING), the layers (TRACE_NEAREST_REACHING) and the kind-A rays outside the trace pass
// (OCCLUDED_KIND_A) go on to FAR_CANDIDATES instead; the Light Bounce's, the paths' and the reflections' alpha-tested
// rays (TRACE_SURFACE_TESTED) are uncapped (capped only under SURFACE_CAPPED, an Experimental row).
static const uint MAX_CANDIDATES = 64u;
// The far cap of REACHING_LOOP's callers (G1-C dv1: 256 from G1's window crossings, a 4x bound a call).
static const uint FAR_CANDIDATES = 256u;

// The share of the sun's light left at which smoke counts as dark: its ray goes no further (each particle a candidate).
// Not this cap's cost: the 80 ms a frame at 4K through 1000 particles once cited here was the 10-29 harness with every
// ray kind meeting the smoke (the instance mask alone took it from 81.5 to 7.9 ms; i7s_, HANDOFF "OLD MG NUMBERS").
static const float SMOKE_DARK = 0.05f;
// A candidate dimming less counts against no ray's particles (corners outside the disk, rims, chords behind its start).
static const float SMOKE_FAINT = 0.05f;

// The TLAS's instance masks (rt_d3d12.hpp: solids 1, the smoke's own instance 2, the leaves' meshes 4): the rays toward
// the sun meet all (ALL_INSTANCES); the others (the ambient, the local lights, the paths, the reflections) leave the
// smoke out in the hardware; Light Through Leaves meets the leaves apart (NO_LEAVES, LEAVES).
static const uint ALL_INSTANCES = 0xFFu;
static const uint NO_LEAVES = 0xFBu;
static const uint SMOKE = 0x02u;
static const uint LEAVES = 0x04u;
// Grass's instances (0x08 placed and shown, 0x10 the swaying grass's cluster BLAS, 0x20 the still copies of what sways there)
// met only by the sun's rays (GRASS) and the ambient's short ones (GRASS_STILL: contact shade needs no sway, and these
// blades' rays cost a quarter of the clusters', ATN's river: 4 ms of the paths): the point lights', the fog's, the Light
// Bounce's, the paths' and the reflections' pass it (most of a frame's rays crossed whole fields of it: ATN's 2026-10-29
// profile, a 4K harness field of 3721 patches: reflections 11 ms).
static const uint NO_GRASS = 0xC7u;
static const uint NO_GRASS_SMOKE = 0xC5u;
static const uint GRASS = 0x18u;
static const uint GRASS_STILL = 0x28u;
// A static solid cut-out's instances (rt_d3d12.hpp CUT_OUT_INSTANCE: a rigid mesh the game alpha-tests): every ray that
// meets the solids meets them, alpha-tested; the rays that cull alpha tests ask them apart (OccludedSolid).
static const uint CUT_OUTS = 0x40u;
static const float GRASS_AMBIENT_RANGE = 0.5f;  // metres: grass's share of the ambient's rays (the AO's and PT AO's)

// The share of the sun's light the smoke along a ray lets through, in the smoke's own TLAS: of the first `particles` that
// dim it at most, twice as many met at most. The sun's and the fog's rays meet the smoke apart from the rest: each particle
// is a candidate. ATN's 2026-11-01 Constantinople profile (the sun's rays 14 -> 138 ms, the fog's 6 -> 143 ms,
// 120K-235K particles of arrows' smoke a frame; its late traces left grass shadows flickering) was the smoke as
// candidates of the main sun and fog rays, fixed by its own ray in helper63 (321434abd); of those frames only the
// 194 ms was the old Mega Geometry smoke's own cluster layout (i7s_; that path stays in rt_d3d12.hpp, ATN: keep).
// Counting those that barely dim left holes and flicker in thick smoke (which a ray met first changes from frame to
// frame; ATN 2026-11-02).
float SmokeTransmittance(float3 origin, float3 direction, float range, uint particles CONE_PARAMETER) {
  if ((flags & SMOKE_MET) == 0u) return 1.f;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(smoke_scene, RAY_FLAG_NONE, SMOKE, ray);
  float transmittance = 1.f;
  uint dimming = 0u;
  uint met = 0u;
  // The sun-only cards apart from the particles' count: a far tree's card is mostly clear, and a low sun's ray through a wood
  // met more of them than the count allows before the one whose test passed (the fog's rays after 4), so it came out lit; which
  // ones came first followed the BLAS, rebuilt each frame: far trees' shadows changing shape all the time (ATN, v40). Past
  // MAX_CANDIDATES of them it counts as blocked, as Occluded does: the same whatever their order (D-3 keeps it here).
  uint cards = 0u;
  while (query.Proceed()) {
    const uint4 record = records[query.CandidateInstanceID() + query.CandidateGeometryIndex()];
    if (((record.z >> 16) & RECORD_SMOKE) != 0u) {
      // rt_smoke: corners +-(1 + opacity, radius), the quad one radius toward the sun of the centre: a soft sphere, only
      // the share of its chord ahead of the ray's start dims (no straight edge where it meets the ground).
      const uint first = record.x + query.CandidatePrimitiveIndex() * 3u;
      const float2 hit = query.CandidateTriangleBarycentrics();
      const float2 corner = UnpackUv(uv_pool[first]);
      const float2 scale = abs(corner);
      const float across = length((corner * (1.f - hit.x - hit.y) + UnpackUv(uv_pool[first + 1u]) * hit.x + UnpackUv(uv_pool[first + 2u]) * hit.y) / scale);
      if (across < 1.f) {
        const float half_chord = scale.y * sqrt(1.f - across * across);
        const float density = (scale.x - 1.f) * (1.f - smoothstep(0.25f, 1.f, across))
                              * saturate((query.CandidateTriangleRayT() - scale.y + half_chord) / (2.f * half_chord));
        transmittance *= 1.f - density;
        if (density > SMOKE_FAINT) ++dimming;
      }
      if (dimming >= particles || ++met >= particles * 2u || transmittance < SMOKE_DARK) query.Abort();
    } else if (++cards > MAX_CANDIDATES || CANDIDATE_PASSES(query, cone)) {
      // A sprite soldier or far tree with it (RT_SUN_ONLY) blocks where its alpha test passes.
      query.CommitNonOpaqueTriangleHit();
      query.Abort();
    }
  }
  return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? 0.f : transmittance;
}

// Whether anything among `instances` lies along `direction` from `origin` within `range` (alpha-tested: leaves, grass
// and cloth by their masks).
bool Occluded(float3 origin, float3 direction, float range, uint instances CONE_PARAMETER) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;
  query.TraceRayInline(scene, scene_ray_flags, instances, ray);
  uint candidates = 0u;
  while (query.Proceed()) {
    if (++candidates > MAX_CANDIDATES || CANDIDATE_PASSES(query, cone)) {
      query.CommitNonOpaqueTriangleHit();
    }
  }
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// The nearest surface among `instances` along a ray toward the sun (alpha-tested as Occluded; its query, committed:
// CommittedStatus says whether one was). Past MAX_CANDIDATES alpha-tested surfaces the last counts: blocked, as
// Occluded's rays are; TraceSurface's cut-out leg keeps it, so X09's one visibility kind (SURFACE_OCCLUDED's
// Occluded(CUT_OUTS)) holds until both legs move together (P14b). The trace pass's sun, ambient and Light Through
// Leaves rays take OCCLUDED_REACHING instead of Occluded's rule (D-3).
#define TRACE_NEAREST(query, ray, instances, cone)                                                 \
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;                                            \
  query.TraceRayInline(scene, scene_ray_flags, (instances), (ray));                                  \
  {                                                                                                  \
    uint trace_candidates = 0u;                                                                      \
    while (query.Proceed()) {                                                                        \
      if (++trace_candidates > MAX_CANDIDATES || CANDIDATE_PASSES(query, cone)) {                   \
        query.CommitNonOpaqueTriangleHit();                                                          \
      }                                                                                              \
    }                                                                                                \
  }

// An alpha-tested query's nearest passed hit (its query, committed): past `candidates` alpha-tested surfaces it ends
// with the nearest passed so far. TRACE_NEAREST_PASSED.
#define TRACE_TESTED(query, ray, ray_flags, instances, candidates, cone)  \
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) query;                 \
  query.TraceRayInline(scene, (ray_flags), (instances), (ray));           \
  {                                                                       \
    uint tested_candidates = 0u;                                          \
    while (query.Proceed()) {                                             \
      if (++tested_candidates > (candidates)) {                           \
        query.Abort();                                                    \
      } else if (CANDIDATE_PASSES(query, cone)) {                         \
        query.CommitNonOpaqueTriangleHit();                               \
      }                                                                   \
    }                                                                     \
  }

// TRACE_NEAREST for NRD's blocker distance (rt_trace's NearestBlocker; the soft sun and the sheets' and the leaves'
// layers take TRACE_NEAREST_REACHING, this only in its lab arms; under RR or hard shadows the sun takes
// OCCLUDED_REACHING): past MAX_CANDIDATES alpha-tested surfaces the query ends with the nearest passed so far, the one
// caller left that ends there (Q5 row 7 (4), cost_caps_q5.md: the last counting committed the 65th candidate and every
// later one, a blocker where none passed and the wrong NRD / soft-shadow distance). CONTROL_TRACE_NEAREST_65TH:
// TRACE_NEAREST, as before. TRACE_NEAREST_UNCAPPED (a lab arm for G1 and D-3, never a player's): TRACE_NEAREST_PASSED
// and OCCLUDED_REACHING without either cap, the exact alpha test along the ray: the reference the fixes and
// CONTROL_TRACE_NEAREST_65TH are judged against.
#if defined(TRACE_NEAREST_UNCAPPED)
static const uint TRACE_NEAREST_CANDIDATES = 0xFFFFFFFFu;
static const uint TRACE_NEAREST_FAR_CANDIDATES = 0xFFFFFFFFu;
#else
static const uint TRACE_NEAREST_CANDIDATES = MAX_CANDIDATES;
static const uint TRACE_NEAREST_FAR_CANDIDATES = FAR_CANDIDATES;
#endif
#if defined(CONTROL_TRACE_NEAREST_65TH)
#define TRACE_NEAREST_PASSED(query, ray, instances, candidates, cone) TRACE_NEAREST(query, ray, instances, cone)
#else
#define TRACE_NEAREST_PASSED(query, ray, instances, candidates, cone) \
  TRACE_TESTED(query, ray, scene_ray_flags, instances, candidates, cone)
#endif

// REACHING_LOOP: TRACE_NEAREST_PASSED's alpha test with a far cap and a culled re-trace (ours, G1 fallback C, g1fb_
// design rev 2), one loop for two kinds of call (D-3, d3_occluded_alpha_cap.md):
// - TRACE_NEAREST_REACHING, the nearest passed hit: the sheets' and the leaves' layers and the soft sun (rt_trace's
//   SunRay: the call's answer is lit or not).
// - OCCLUDED_REACHING, accept-first as Occluded (blocked or not): the trace pass's sun under RR or hard shadows, Light
//   Through Leaves' rays (LeafHit's too) and the ambient's. The first commit ends an accept-first search (DXR spec), so
//   there the commit-aware cut below never sees a committed hit: only the far cap acts.
// - TRACE_SURFACE_TESTED (P14, below), with its own values: the Light Bounce's, the paths' and the reflections' rays.
// A call with nothing committed by candidate `near_cap` + 1 goes on alpha-testing up to `far_cap`; still nothing
// there, its query is traced once more (`continues`) with the alpha-tested surfaces culled (one Proceed): a solid one.
// Calls that committed something by then, or met <= `near_cap`, are as TRACE_NEAREST_PASSED (OCCLUDED_REACHING: as
// Occluded). It changes only sparse-alpha stacks (edge-on fences, thin cards toward a low sun, leaves without
// micromaps: Opacity Micromaps (Leaves) off or no DXR 1.2), toward the uncapped test. Smoke is not among them since
// D-3 O-1 (5b625728c, rt_d3d12.hpp): every sun-alone capture is in the smoke's BLAS (SMOKE), which no caller's mask
// includes.
// Cost a capped call: up to 4x the alpha tests and one culled traversal; the layer loops call it up to THIN_HITS times
// a ray. TRACE_SURFACE_TESTED's default has no cap: its cost is the scene's.
// Cut-outs without a baked micromap past the far cap are culled by the re-trace: still lit there. NearestBlocker (a
// distance only, after its callers set visibility; grass) keeps TRACE_NEAREST_PASSED; the grass rays,
// SmokeTransmittance and Occluded elsewhere keep MAX_CANDIDATES. The callers' contract (S3): ray_flags never holds
// FORCE_OPAQUE / FORCE_NON_OPAQUE / CULL_OPAQUE (OR'd with CULL_NON_OPAQUE: invalid, DXR spec); near_cap <= far_cap;
// side-effect-free arguments (the re-trace reads ray, ray_flags and instances again). ours:
// - dv1: NVIDIA's samples (RTXDI, RTXPT, NRD-Sample, Falcor) have no candidate cap. The far cap and the commit-aware cut
//   are ours: 256 from G1's w8 window crossings (quartiles 56 / 129 / 297), a 4x bound a call.
// - dv2: CULL_NON_OPAQUE, not FORCE_OPAQUE (every clear leaf would block: the old 65th rule).
// - dv3: one Proceed, as OccludedSolid / TraceSurface and RTXDI's GetConservativeVisibility: an OMM-unknown candidate
//   (only a non-conforming driver yields one: the spec culls unknown states under CULL_NON_OPAQUE) ends it with what it
//   has, lit if nothing was committed before it ("if unsure, visible"), never the unbounded walk the cap exists against.
// - dv4: the same RayQuery traced again (DXR spec: TraceRayInline may be called again at any time), only when nothing is
//   committed, so it drops nothing.
// - dv5 / dv6: the call's own instances and ray flags (2-state only under Fast Leaf Shadows, the player's own).
// - dv8: RTXDI's culled ray is a resampling-only test (its final shading is uncapped); here it is the final answer past
//   the far cap: the nearest hit for TRACE_NEAREST_REACHING (the sites read its distance), the first accepted for
//   OCCLUDED_REACHING.
// - A loop of its own beside TRACE_TESTED (design [N6]): the shared loop with a far cap changed rt_bounce.h's bytes
//   (DXC did not fold `t > 64 && (t > 64 || CommittedStatus())`), so every other shader keeps today's bytes this way.
// - The re-trace's CULL_NON_OPAQUE is a dynamic flag (the template lacks it, so not the spec's template fast path, a
//   deviation from it and RTXDI's template flag; the callers read query.Committed*()); it costs only on calls with
//   nothing committed past the far cap.
// TRACE_NEAREST_UNCAPPED and CONTROL_TRACE_NEAREST_65TH: TRACE_NEAREST_REACHING is TRACE_NEAREST_PASSED's arm;
// OCCLUDED_REACHING stays the loop: without either cap under TRACE_NEAREST_UNCAPPED (the exact accept-first test),
// with the player's caps under CONTROL_TRACE_NEAREST_65TH (D-3's control arm is the base helper).
// CONTROL_TRACE_NEAREST_NO_CONTINUATION (a lab arm, G1 v3's fb_noc): the far cap without the re-trace, both callers.
#if defined(CONTROL_TRACE_NEAREST_NO_CONTINUATION)
static const bool TRACE_NEAREST_CONTINUES = false;
#else
static const bool TRACE_NEAREST_CONTINUES = true;
#endif
#define REACHING_LOOP(query, query_flags, ray, ray_flags, instances, near_cap, far_cap, continues, cone)    \
  SCENE_QUERY(query_flags) query;                                                                           \
  query.TraceRayInline(scene, (ray_flags), (instances), (ray));                                             \
  {                                                                                                         \
    uint reaching_candidates = 0u;                                                                          \
    while (query.Proceed()) {                                                                               \
      if (++reaching_candidates > (near_cap)                                                                \
          && (reaching_candidates > (far_cap) || query.CommittedStatus() != COMMITTED_NOTHING)) {           \
        query.Abort();                                                                                      \
      } else if (CANDIDATE_PASSES(query, cone)) {                                                           \
        query.CommitNonOpaqueTriangleHit();                                                                 \
      }                                                                                                     \
    }                                                                                                       \
    if ((continues) && reaching_candidates > (far_cap) && query.CommittedStatus() == COMMITTED_NOTHING) {   \
      query.TraceRayInline(scene, (ray_flags) | RAY_FLAG_CULL_NON_OPAQUE, (instances), (ray));              \
      query.Proceed();                                                                                      \
    }                                                                                                       \
  }
#if defined(TRACE_NEAREST_UNCAPPED) || defined(CONTROL_TRACE_NEAREST_65TH)
#define TRACE_NEAREST_REACHING(query, ray, instances, cone) \
  TRACE_NEAREST_PASSED(query, ray, instances, TRACE_NEAREST_CANDIDATES, cone)
#else
#define TRACE_NEAREST_REACHING(query, ray, instances, cone)                                                 \
  REACHING_LOOP(query, RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, ray, scene_ray_flags, instances,                \
                TRACE_NEAREST_CANDIDATES, TRACE_NEAREST_FAR_CANDIDATES, TRACE_NEAREST_CONTINUES, cone)
#endif
#define OCCLUDED_REACHING(query, ray, instances, cone)                                                      \
  REACHING_LOOP(query, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, ray, \
                scene_ray_flags, instances, TRACE_NEAREST_CANDIDATES, TRACE_NEAREST_FAR_CANDIDATES,         \
                TRACE_NEAREST_CONTINUES, cone)

// Kind A outside the trace pass (D-3 O-2 / O-3 / O-5, d3_occluded_alpha_cap.md 1.2 and 6.4): the local lights' shadow
// rays (rt_lights, DiVisible, the paths' and the probe's NEE, ReuseTexel's lamp), the fog's light and sun rays, the paths'
// sun (SunLit) and the reflections' occlusion ray. They take OCCLUDED_REACHING's rule (alpha-tested to FAR_CANDIDATES,
// then culled), the trace pass's since D-3, in place of Occluded's blocked past MAX_CANDIDATES (gate G-KA, R-710 /
// R-711 / R-713; ATN 12-08 Q55 (b): everywhere, reflections too). CONTROL_KIND_A_CAPPED (a lab arm, never a
// player's): every site calls Occluded as before, the old bytes. The grass's GRASS_STILL rays and SmokeTransmittance
// keep the cap (the grass windows it exists for; ATN v40's order-free cards), as in the trace pass. SURFACE_OCCLUDED
// on cs_6_5 or Leaves off is D-3 O-5's other half (P14a, R-801). Static: a library (rt_path_ser.lib_6_9) emits
// unused external functions too.
#if !defined(CONTROL_KIND_A_CAPPED)
static bool OccludedReaching(float3 origin, float3 direction, float range, uint instances CONE_PARAMETER) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  OCCLUDED_REACHING(query, ray, instances, cone)
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}
#define OCCLUDED_KIND_A(origin, direction, range, instances, cone) \
  OccludedReaching(origin, direction, range, instances CONE_ARGUMENT(cone))
#else
#define OCCLUDED_KIND_A(origin, direction, range, instances, cone) \
  Occluded(origin, direction, range, instances CONE_ARGUMENT(cone))
#endif

// Whether a solid surface lies along a ray: alpha-tested ones are culled in the hardware (the solid parts of leaves with
// opacity micromaps stay), the smoke's and the grass's instances left out (a culled blade blocks nothing, and the ray
// walked every field it crossed). A ray goes on through every culled one (through a canopy 5x the cost of alpha tests
// ending at the first leaf), so only from surfaces facing away from the sun. Solid cut-outs (CUT_OUTS: a fence, a thatched
// house) block where their alpha test passes, in a query of their own: culled with the leaves, every part of a building
// without a known micromap state (its bake on its way; a wall's triangle over more than a texture's width is unknown
// opaque, rt_omm_uvs) let the sun through onto what faces away in its shadow (ATN's debug41). Told apart from leaves'
// candidates in one query's loop, dense leaves cost the paths 2 to 4 times as much (4K harness leaf storm).
bool OccludedSolid(float3 origin, float3 direction, float range CONE_PARAMETER) {
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query;
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
  query.Proceed();
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT
         || Occluded(origin, direction, range, CUT_OUTS CONE_ARGUMENT(cone));
}

// TRACE_SURFACE's alpha-tested query (no micromaps, or LEAF_MICROMAPS off): uncapped by default, NVIDIA's way (P14,
// ATN 12-11: audit_ours_designs_1211 #29). Every candidate is alpha-tested and every pass committed, so the call keeps
// the nearest pass, as RTXPT's scatter ray (src: RTXPT Rtxpt\Shaders\PathTracerBridgeDonut.hlsli :156-182,
// traceScatterRay's `while (rayQuery.Proceed())`) and RTXDI's final visibility (src: RTXDI
// Samples\FullSample\...\RAB_VisibilityTest.hlsli :107-121, GetFinalVisibility's loop) do. The old rule (the 65th
// candidate on as a miss: the sky in the paths and reflections, no light in the Light Bounce) is gone.
// SURFACE_CAPPED (flags; ATN 12-11: an Experimental row to compare both at the end, off by default): P14's cap
// (d_p14_1205 option C + rev 12-08 P14C), the nearest pass up to FAR_CANDIDATES, then the culled re-trace. [OURS] its
// one reason was a per-ray bound against a TDR (uncapped on the densest stress, T-P14's risk rows: no frame over 84 ms,
// 5-6 % slower than the cap there; normal views equal). The host sets it from rt_d3d12.hpp TRACE_SURFACE_CAPPED: the
// bit of RT_NO_KEPT (host-only), which the trace's flags then never carry, as RT_START_PAST is SHEETS_MET's.
// Lab arms (never a player's): CONTROL_SURFACE_CAPPED (the bit on in every dispatch); CONTROL_SURFACE_NO_CONTINUATION
// (the cap without the re-trace) and MUTANT_SURFACE_VISIBLE_AT_CAP (below) imply the cap; SURFACE_CULLED_AT_CAP
// (option A: the re-trace at the 65th); MUTANT_SURFACE_65TH (the 65th commits) and MUTANT_SURFACE_CAP_32 (a miss past
// 32): the mutants must fail G-P14's direction rule. -D SURFACE_UNCAPPED (G-P14's old exact arm) is a no-op: the
// default.
static const uint SURFACE_CAPPED = 64u;
#if defined(SURFACE_CULLED_AT_CAP)
static const uint SURFACE_CANDIDATES = MAX_CANDIDATES;
static const uint SURFACE_FAR_CANDIDATES = MAX_CANDIDATES;
#else
#if defined(CONTROL_SURFACE_CAPPED) || defined(CONTROL_SURFACE_NO_CONTINUATION) || defined(MUTANT_SURFACE_VISIBLE_AT_CAP)
#define SURFACE_CAP_ON true
#else
#define SURFACE_CAP_ON ((flags & SURFACE_CAPPED) != 0u)
#endif
// Off, no call's count reaches either: REACHING_LOOP's Abort and re-trace never run. Their callers read them into locals
// before the loop (one flag read a call).
#define SURFACE_CANDIDATES (SURFACE_CAP_ON ? MAX_CANDIDATES : 0xFFFFFFFFu)
#define SURFACE_FAR_CANDIDATES (SURFACE_CAP_ON ? FAR_CANDIDATES : 0xFFFFFFFFu)
#endif
#if defined(CONTROL_SURFACE_NO_CONTINUATION)
static const bool SURFACE_CONTINUES = false;
#else
static const bool SURFACE_CONTINUES = true;
#endif
#if defined(MUTANT_SURFACE_65TH)
#define TRACE_SURFACE_TESTED(query, ray, cone) TRACE_NEAREST(query, ray, NO_GRASS_SMOKE, cone)
#elif defined(MUTANT_SURFACE_CAP_32)
#define TRACE_SURFACE_TESTED(query, ray, cone) TRACE_TESTED(query, ray, RAY_FLAG_NONE, NO_GRASS_SMOKE, 32u, cone)
#else
#define TRACE_SURFACE_TESTED(query, ray, cone)                                                              \
  const uint query##_cap = SURFACE_FAR_CANDIDATES;                                                          \
  REACHING_LOOP(query, RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, ray, RAY_FLAG_NONE, NO_GRASS_SMOKE,             \
                query##_cap, query##_cap, SURFACE_CONTINUES, cone)
#endif

// Whether kind B's alpha-tested scene blocks a ray (no micromaps, or LEAF_MICROMAPS off): TRACE_SURFACE_TESTED's rule
// as an accept-first query, so a sample is validated under the rule that made it (X09, Lin et al. 2022). Uncapped, it
// is RTXPT's visibility ray (src: RTXPT Rtxpt\Shaders\PathTracerBridgeDonut.hlsli :119-142, traceVisibilityRay:
// accept-first, no cap) and tests every candidate up to the sample, as the sample's ray did. Under SURFACE_CAPPED one
// rule, not always one answer (d_p14 4.8a): past FAR_CANDIDATES the two queries may meet other candidates; its near cap
// SURFACE_CANDIDATES never acts there: the commit-aware cut needs a commit, and an accept-first search ends at its
// first one (src: DXR spec Raytracing.md :1175 [6]). scene_ray_flags as Occluded had (dv-P5: RAY_FLAG_NONE in every
// kernel that calls it). MUTANT_SURFACE_VISIBLE_AT_CAP (a lab arm, never a player's; it implies the cap): visible past
// MAX_CANDIDATES with nothing committed, no re-trace; it must fail G-P14's rule 4c. Static: a library (rt_path_ser.lib_6_9)
// emits unused external functions too.
static bool SurfaceTestedOccluded(float3 origin, float3 direction, float range, uint instances CONE_PARAMETER) {
#if defined(MUTANT_SURFACE_VISIBLE_AT_CAP)
  const uint far_candidates = MAX_CANDIDATES;
  const bool continues = false;
#else
  const uint far_candidates = SURFACE_FAR_CANDIDATES;
  const bool continues = SURFACE_CONTINUES;
#endif
  const uint near_candidates = SURFACE_CANDIDATES;
  RayDesc ray;
  ray.Origin = origin;
  ray.Direction = direction;
  ray.TMin = 0.f;
  ray.TMax = range;
  REACHING_LOOP(query, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES, ray,
                scene_ray_flags, instances, near_candidates, far_candidates, continues, cone)
  return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// Whether TRACE_SURFACE's surfaces block a ray (the smoke and the grass left out): the visibility of the samples its rays
// found, the paths' and the reflections' (their validation, reuse, shift and final rays). src: Lin et al. 2022, "Generalized
// Resampled Importance Sampling" (one target function in every domain: a sample tested by another visibility than the one
// that made it biases its reuse; critic X09, fidelity rt_core F8 / B1). With opacity micromaps OccludedSolid (TRACE_SURFACE's
// culled query and its cut-outs' alpha test, X10: the leaves' solid micro-triangles block, their unknown ones not), where
// Occluded's alpha test let every leaf block: under canopies a reused sample's light went dark that the paths saw lit.
// Else SurfaceTestedOccluded (TRACE_SURFACE's alpha test, uncapped as its rays; under SURFACE_CAPPED their cap and
// re-trace too, d_p14_1205), also where the leaves have no micromaps (LEAF_MICROMAPS off), as TRACE_SURFACE
// alpha-tests them there. CONTROL_VISIBILITY_ALPHA_TESTED: Occluded in every build, as before X10;
// CONTROL_SURFACE_LEAVES_CULLED: OccludedSolid without leaf micromaps too. A macro where it is one call: the call each
// site made before, so the controls compile to the same bytes.
#if defined(OPACITY_MICROMAPS) && !defined(CONTROL_VISIBILITY_ALPHA_TESTED) && !defined(CONTROL_SURFACE_LEAVES_CULLED)
bool SurfaceOccluded(float3 origin, float3 direction, float range CONE_PARAMETER) {
  if ((flags & LEAF_MICROMAPS) == 0u) {
    return SurfaceTestedOccluded(origin, direction, range, NO_GRASS_SMOKE CONE_ARGUMENT(cone));
  }
  return OccludedSolid(origin, direction, range CONE_ARGUMENT(cone));
}
#define SURFACE_OCCLUDED(origin, direction, range, cone) \
  SurfaceOccluded((origin), (direction), (range) CONE_ARGUMENT(cone))
#elif defined(OPACITY_MICROMAPS) && !defined(CONTROL_VISIBILITY_ALPHA_TESTED)
#define SURFACE_OCCLUDED(origin, direction, range, cone) \
  OccludedSolid((origin), (direction), (range) CONE_ARGUMENT(cone))
#elif defined(CONTROL_VISIBILITY_ALPHA_TESTED)
#define SURFACE_OCCLUDED(origin, direction, range, cone) \
  Occluded((origin), (direction), (range), NO_GRASS_SMOKE CONE_ARGUMENT(cone))
#else
#define SURFACE_OCCLUDED(origin, direction, range, cone) \
  SurfaceTestedOccluded((origin), (direction), (range), NO_GRASS_SMOKE CONE_ARGUMENT(cone))
#endif

// The nearest surface along a ray of the Light Bounce, its paths or the reflections (its query, committed:
// CommittedStatus says whether one was; the smoke left out). With opacity micromaps solid surfaces only, the leaves'
// solid parts among them (an alpha test for every candidate nearer than the hit, grass by the dozen, made them cost up
// to 30 ms a frame, ATN 2026-10-29), and the solid cut-outs where their alpha test passes (X10, below); else
// alpha-tested, uncapped (TRACE_SURFACE_TESTED; with micromaps too where the leaves have none).
#if defined(OPACITY_MICROMAPS) && !defined(CONTROL_SURFACE_CUT_OUTS_CULLED)
// TRACE_SURFACE's hit with opacity micromaps, read as a RayQuery's committed one (its callers' query.Committed*()).
struct SurfaceHit {
  uint status;
  float ray_t;
  uint instance_id;
  uint geometry_index;
  uint primitive_index;
  float3x4 object_to_world;
  uint CommittedStatus() { return status; }
  float CommittedRayT() { return ray_t; }
  uint CommittedInstanceID() { return instance_id; }
  uint CommittedGeometryIndex() { return geometry_index; }
  uint CommittedPrimitiveIndex() { return primitive_index; }
  float3x4 CommittedObjectToWorld3x4() { return object_to_world; }
};
// X13 (rt_path.hlsli PathRadiance): in the SER build TraceSurface also hands back the committed hit's HitObject,
// for MaybeReorderThread (CONTROL_SER_FIRST_HINT: not, today's bytes).
#if defined(PATH_REORDER) && !defined(CONTROL_SER_FIRST_HINT)
#define SURFACE_HIT_OBJECT
#define SURFACE_TAKE_HIT_OBJECT(query) hit_object = dx::HitObject::FromRayQuery(query);
#else
#define SURFACE_TAKE_HIT_OBJECT(query)
#endif
// A query's committed triangle hit into a SurfaceHit.
#define SURFACE_TAKE(hit, query)                                \
  hit.status = COMMITTED_TRIANGLE_HIT;                          \
  hit.ray_t = query.CommittedRayT();                            \
  hit.instance_id = query.CommittedInstanceID();                \
  hit.geometry_index = query.CommittedGeometryIndex();          \
  hit.primitive_index = query.CommittedPrimitiveIndex();        \
  hit.object_to_world = query.CommittedObjectToWorld3x4();      \
  SURFACE_TAKE_HIT_OBJECT(query)

// The culled query's nearest solid hit, then the solid cut-outs (CUT_OUTS) up to it, alpha-tested as TRACE_NEAREST (as
// Occluded, the sun's and the lights' rays, and OccludedSolid's second query see them), the nearer kept. ours (X10, critic
// rt_core B2): culled with the leaves, a cut-out's micro-triangles of no known state (its bake on its way; a wall's
// triangle over more than a texture's width is unknown opaque, rt_omm_uvs) were holes to the paths, the bounce, SHaRC and
// the reflections: light through thatched houses, fences, palisades; PathRadiance's sky test covered its misses only.
// The leaves stay culled (their alpha tests' cost above); the cut-outs' own query keeps the alpha tests to them (2-state
// where SceneRayFlags ran: rt_trace's shown ray under Fast Leaf Shadows, as its sun rays). Where the leaves have no
// micromaps (LEAF_MICROMAPS off: the player's Opacity Micromaps (Leaves) off) the culled query lost every leaf: ours, the
// alpha-tested query instead, as a GPU without DXR 1.2 traces (review rfx4b_ MUST 2). CONTROL_SURFACE_LEAVES_CULLED: culled
// there too, as before. CONTROL_SURFACE_CUT_OUTS_CULLED: the culled query alone (and PathRadiance's sky test), today's macro
// to the byte.
#if defined(SURFACE_HIT_OBJECT)
SurfaceHit TraceSurface(RayDesc ray CONE_PARAMETER, out dx::HitObject hit_object) {
  hit_object = dx::HitObject::MakeNop();  // no hit
#else
SurfaceHit TraceSurface(RayDesc ray CONE_PARAMETER) {
#endif
  SurfaceHit hit = (SurfaceHit)0;
#if !defined(CONTROL_SURFACE_LEAVES_CULLED)
  if ((flags & LEAF_MICROMAPS) == 0u) {
    TRACE_SURFACE_TESTED(tested, ray, cone)
    if (tested.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
      SURFACE_TAKE(hit, tested)
    }
    return hit;
  }
#endif
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) solid;
  solid.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
  solid.Proceed();
  if (solid.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    SURFACE_TAKE(hit, solid)
    ray.TMax = hit.ray_t;
  }
  TRACE_NEAREST(cut_out, ray, CUT_OUTS, cone)
  if (cut_out.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
    SURFACE_TAKE(hit, cut_out)
  }
  return hit;
}
#if defined(SURFACE_HIT_OBJECT)
#define TRACE_SURFACE(query, ray, cone) \
  dx::HitObject query##_object;         \
  SurfaceHit query = TraceSurface(ray CONE_ARGUMENT(cone), query##_object);
#else
#define TRACE_SURFACE(query, ray, cone) SurfaceHit query = TraceSurface(ray CONE_ARGUMENT(cone));
#endif
#elif defined(OPACITY_MICROMAPS)
#define TRACE_SURFACE(query, ray, cone)                                              \
  SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) query; \
  query.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, (ray));                 \
  query.Proceed();
#else
#define TRACE_SURFACE(query, ray, cone) TRACE_SURFACE_TESTED(query, ray, cone)
#endif

// A normal's octahedral fold onto [-1, 1]^2 and its unfold (src: Cigolle et al. 2014, "A Survey of Efficient
// Representations for Independent Unit Vectors", JCGT 3(2), the octahedral map), the quantizers apart: OctahedralEncode /
// Decode's 16 + 16 and rt_path.hlsli's G4 8 + 8 (pd5r_: one fold for both). ours: macros, not functions, so Encode /
// Decode expand to the tokens they had and every header stays byte-equal (functions reordered the rt_path builds' phis,
// as LIGHT_PREVIOUS_* in rt_light_tiles.hlsli). OCTAHEDRAL_FOLD scales `normal` (a local) to |x| + |y| + |z| = 1 and
// declares `folded`; OCTAHEDRAL_UNFOLD declares `normal` from `folded`, not normalized.
#define OCTAHEDRAL_FOLD(normal, folded)                    \
  normal /= abs(normal.x) + abs(normal.y) + abs(normal.z); \
  float2 folded = normal.xy;                               \
  if (normal.z < 0.f) folded = (1.f - abs(normal.yx)) * select(normal.xy >= 0.f, 1.f, -1.f);
#define OCTAHEDRAL_UNFOLD(folded, normal)                              \
  float3 normal = float3(folded, 1.f - abs(folded.x) - abs(folded.y)); \
  if (normal.z < 0.f) normal.xy = (1.f - abs(normal.yx)) * select(normal.xy >= 0.f, 1.f, -1.f);

uint OctahedralEncode(float3 normal) {
  OCTAHEDRAL_FOLD(normal, encoded)
  const int2 quantized = int2(round(clamp(encoded, -1.f, 1.f) * 32767.f));
  return (uint(quantized.x) & 0xFFFFu) | (uint(quantized.y) << 16);
}

float3 OctahedralDecode(uint packed) {
  const float2 encoded = float2(int2(packed << 16, packed) >> 16) / 32767.f;
  OCTAHEDRAL_UNFOLD(encoded, normal)
  return normalize(normal);
}

// f32tof16 rounds toward zero (D3D11.3 3.2.2), so a value stored again each frame would drift toward 0. This returns
// the nearer of the truncated half and the next one away from zero (a tie keeps the truncated one, not the even one).
// From 65504 on, inf and NaN come back as f32tof16 gives them, and the result stays within 16 bits.
uint F32ToF16Nearest(float value) {
  const uint truncated = f32tof16(value);
  if ((truncated & 0x7FFFu) >= 0x7BFFu) return truncated;
  const float magnitude = abs(value);
  return (magnitude - abs(f16tof32(truncated)) > abs(f16tof32(truncated + 1u)) - magnitude) ? truncated + 1u : truncated;
}

// A hit triangle's normal (the record's pool, in its BLAS's space: turned by the instance's transform), facing back
// along the ray.
float3 HitNormal(uint record_index, uint primitive, float3 direction, float3x4 object_to_world) {
  const float3 normal = normalize(mul((float3x3)object_to_world, OctahedralDecode(normal_pool[records[record_index].y + primitive])));
  return (dot(normal, direction) > 0.f) ? -normal : normal;
}

// A pixel's four neighbours' positions (clamped to the screen): what SurfaceNormal and Planar read. Loaded with the pixel's
// own position, they cost one wait, not one after each test (Nsight at 4K: the paths' and the reflections' starts waited
// for their screen loads two and three times over, 17% and 22% of the passes).
struct Neighbours {
  float4 left;
  float4 right;
  float4 above;
  float4 below;
};

Neighbours LoadNeighbours(int2 pixel) {
  const int2 last = int2(width, height) - 1;
  Neighbours neighbours;
  neighbours.left = positions[clamp(pixel - int2(1, 0), 0, last)];
  neighbours.right = positions[clamp(pixel + int2(1, 0), 0, last)];
  neighbours.above = positions[clamp(pixel - int2(0, 1), 0, last)];
  neighbours.below = positions[clamp(pixel + int2(0, 1), 0, last)];
  return neighbours;
}

// The surface's normal from the neighbour nearer in depth on each axis (none across depth edges), facing the camera.
float3 SurfaceNormalOf(int2 pixel, float4 position, Neighbours neighbours) {
  const int2 last = int2(width, height) - 1;
  const float4 left = neighbours.left;
  const float4 right = neighbours.right;
  const float4 above = neighbours.above;
  const float4 below = neighbours.below;
  // At the screen's edge the neighbour past it is the pixel itself: the one inside (else no normal, and a reflection's ray turned
  // back toward the camera: a black line down each side of the water, ATN 2026-11-03).
  const float3 along_x = (pixel.x == 0 || (pixel.x != last.x && abs(right.w - position.w) < abs(left.w - position.w))) ? right.xyz - position.xyz : position.xyz - left.xyz;
  const float3 along_y = (pixel.y == 0 || (pixel.y != last.y && abs(below.w - position.w) < abs(above.w - position.w))) ? below.xyz - position.xyz : position.xyz - above.xyz;
  const float3 to_camera = sun[uint2(1, 0)].xyz - position.xyz;
  float3 normal = cross(along_y, along_x);
  const float normal_length = length(normal);
  normal = (normal_length > 0.f) ? normal / normal_length : normalize(to_camera);
  return (dot(normal, to_camera) < 0.f) ? -normal : normal;
}

float3 SurfaceNormal(int2 pixel, float4 position) {
  return SurfaceNormalOf(pixel, position, LoadNeighbours(pixel));
}

// Off a surface by 3 mm plus 0.1% of the depth (depth precision and coarser far geometry grow with distance). The rays leave
// by this along the normal and again toward the sun: at 2 cm they started past cheek guards and helmet rims, the sun came
// through them (ATN's debug35).
// R-933 test switches (build.ps1 RENODX_TW_CONTROL_DEFINES; unset: today's): SURFACE_OFFSET_SCALE=<x> that offset x
// times (the 4K arms 0.25 / 0.5); SURFACE_OFFSET_DERIVED the offset from the position's own error instead (times
// SURFACE_OFFSET_SCALE when both): the depth's step at that distance, t^2 / (n 2^24) for a 24-bit UNORM depth with the
// near plane n ([REF: D3D11.3 functional spec, FLOAT -> UNORM round to nearest]; Attila's projection: standard depth,
// n 1 m, far 12987 m, its depth D24 (w1_harn_1207 depth_fit v2 on night1_battle); a float32 depth has the same step for
// z >= 0.5), 4 steps [OURS: rt_positions' float32 unprojection moved the depth 1.25-1.63 steps (median, depth_fit v2),
// doubled for its tail, plus the half step of the rounding]; and 16 float32 ulps of the farthest the position can lie
// from the world's origin (the camera's distance from it plus t), the unprojection's and the ray test's own rounding
// across the ray [REF: Waechter and Binder 2019, "A Fast and Robust Method for Avoiding Self-Intersection", Ray Tracing
// Gems ch. 6: offsets in ulps of the position's magnitude; OURS: 16, not their 256 for hit points from a transformed
// ray (ours come from the depth), no local copy of the chapter]. The near plane (1 m in the step's 2^-24 / n) is
// Attila's: another game's needs its own (the host's projection) before this ships.
#if defined(SURFACE_OFFSET_DERIVED) && !defined(SURFACE_OFFSET_SCALE)
#define SURFACE_OFFSET_SCALE 1.f
#endif
float SurfaceOffset(float depth) {
#if defined(SURFACE_OFFSET_DERIVED)
  return SURFACE_OFFSET_SCALE
         * (depth * depth * (4.f / 16777216.f) + (length(sun[uint2(1, 0)].xyz) + depth) * (16.f / 8388608.f));
#elif defined(SURFACE_OFFSET_SCALE)
  return SURFACE_OFFSET_SCALE * (0.0029994224f + depth * 0.001f);
#else
  return 0.0029994224f + depth * 0.001f;
#endif
}

// Where a path's next ray (TMin 0) starts from a surface it met at `position`: NVIDIA's start, 4 fp32 ulps of
// max(1/1024, max |position|) along the face normal `leaving_normal` on the side the ray leaves (the back side for a ray
// through a leaf or a sheet). src: RTXPT 1.9.0 Rtxpt/Shaders/PathTracer/PathTracerHelpers.hlsli:22-38, ComputeRayOrigin's
// world-space overload (from Remix ray_utilities.h calculateRayOffset), at every scatter (PathTracerHandleHit.hlsli:75,
// ShadingData.hlsli:132-135: reflection and transmission side) with TMin 0 (PathState.hlsli:266-269). Forced by our
// inputs: `position` is the ray's origin + direction x t (RTXPT's is barycentric), and the error scale is the point's
// alone (RTXPT adds the triangle's extent, PathTracerSurfaceBridgeDonut.hlsli:306-308; the helper binds no vertex
// positions). R-1941 (ATN 12-16): replaces R-593's start (SurfaceOffset along the normal, then back along the incoming
// ray), which no NVIDIA tracer has; in ATN's street recordings NVIDIA's lost no more paths (R-1941 read E).
float3 LeavingOrigin(float3 position, float3 leaving_normal) {
  return position + leaving_normal * (max(1.f / 1024.f, max(abs(position.x), max(abs(position.y), abs(position.z)))) * (4.f / 8388608.f));
}

// Whether the four neighbours lie on the pixel's surface (`normal`: its plane): not a corner, crack or edge, where the
// normal from the depth can be wrong.
bool PlanarOf(float4 position, float3 normal, Neighbours neighbours) {
  const float4 sides[4] = {neighbours.left, neighbours.right, neighbours.above, neighbours.below};
  [unroll]
  for (uint side = 0u; side < 4u; ++side) {
    const float4 neighbour = sides[side];
    const float3 to_neighbour = neighbour.xyz - position.xyz;
    if (neighbour.w <= 0.f || abs(dot(to_neighbour, normal)) > 0.2f * length(to_neighbour)) return false;
  }
  return true;
}

// PlanarOf's with each neighbour loaded only when the one before passed.
bool Planar(int2 pixel, float4 position, float3 normal) {
  static const int2 SIDES[4] = {int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};
  const int2 last = int2(width, height) - 1;
  [unroll]
  for (uint side = 0u; side < 4u; ++side) {
    const float4 neighbour = positions[clamp(pixel + SIDES[side], 0, last)];
    const float3 to_neighbour = neighbour.xyz - position.xyz;
    if (neighbour.w <= 0.f || abs(dot(to_neighbour, normal)) > 0.2f * length(to_neighbour)) return false;
  }
  return true;
}

// Where a pixel's own rays leave from: off its surface along the normal where it is planar, else toward the camera,
// whose way is clear (along a wrong normal a start can land in or past the geometry beside it: light in the cracks
// where wall parts meet, ATN 2026-10-29).
float3 RayOrigin(float4 position, float3 normal, bool planar) {
  return position.xyz + (planar ? normal : normalize(sun[uint2(1, 0)].xyz - position.xyz)) * SurfaceOffset(position.w);
}

// Interleaved gradient noise (Jimenez 2014, "Next Generation Post Processing in Call of Duty: Advanced Warfare"): a value
// per pixel that is even over every few neighbours, moved each frame.
#if defined(NOISE_SEED_TERM)
// `position`: the caller's pixel without its frame terms (the one-argument form passes `pixel`).
// NOISE_SEED_TERM (lab builds only: build.ps1 RENODX_TW_CONTROL_DEFINES; a player's helper has none): a harness seed
// (noise_seed; 0: the game's noise) adds its term inside the outer frac: a screen-uniform turn, NVIDIA MathLib's
// Sequence::Weyl1D(0, seed) (NRD-Sample shifts its blue noise per index so), and a tilt of `position`,
// (Weyl2D(0.5, seed) - 0.5) x NOISE_SEED_SLOPE cycles a pixel. ours, the tilt: IGN reads the pixel through one dot
// product, so a toroidal pixel shift is a turn too, and seeds a turn apart stay correlated over the picture; tilted, two
// seeds differ by a plane wave of turns, which a mean over the picture's pixels averages out (igs_spec.md). Seed 0's
// term is + 0 (each product 0, Weyl2D(0.5, 0) - 0.5 = 0): x + 0 = x, the game's bits.
float InterleavedGradientNoise(float2 pixel, float2 position) {
  pixel += 5.588238f * (float)(frame & 63u);
  return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f)))
              + dot(float3(position, 1.f),
                    float3((frac(0.5f + float2(float(noise_seed * 12664745u), float(noise_seed * 9560333u)) / 16777216.f) - 0.5f) * NOISE_SEED_SLOPE,
                           frac(float(noise_seed * 10368889u) / 16777216.f))));
}

float InterleavedGradientNoise(float2 pixel) {
  return InterleavedGradientNoise(pixel, pixel);
}
#else
float InterleavedGradientNoise(float2 pixel) {
  pixel += 5.588238f * (float)(frame & 63u);
  return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}
#endif

// A point of a disk of `radius` facing `axis` (`u` in 0-1 each: uniform over it), from its centre: the sun's disk (its
// tan) for a jittered sun ray, a light's for a soft shadow.
float3 DiskPoint(float3 axis, float radius, float2 u) {
  const float3 tangent = normalize(cross((abs(axis.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f), axis));
  const float angle = u.y * 6.28318531f;
  return (tangent * cos(angle) + cross(axis, tangent) * sin(angle)) * (sqrt(u.x) * radius);
}

// A spot of the surface a planar pixel shows, `spot` (each -0.5 to 0.5) across it, from its centre: several rays a pixel
// (Ray Tracing at Output Resolution) start from the output pixels it stands for. Half its neighbours' span each way.
float3 PixelSpot(int2 pixel, float2 spot) {
  const int2 last = int2(width, height) - 1;
  const float3 across = positions[clamp(pixel + int2(1, 0), 0, last)].xyz - positions[clamp(pixel - int2(1, 0), 0, last)].xyz;
  const float3 down = positions[clamp(pixel + int2(0, 1), 0, last)].xyz - positions[clamp(pixel - int2(0, 1), 0, last)].xyz;
  return (across * spot.x + down * spot.y) * 0.5f;
}

// The `ray`th of a pixel's spots (R2 sequence turned by `turn`), each axis -0.5 to 0.5.
float2 SpotOf(uint ray, float turn) {
  return frac(float2(0.5f, 0.5f) + (float)ray * float2(0.7548777f, 0.5698403f) + turn) - 0.5f;
}

// pcg4d (Jarzynski and Olano 2020, "Hash Functions for GPU Rendering"): four 32-bit values from four. Its lanes multiply
// each other, so no linear relation between the inputs (a frame against a dimension) gives equal results.
uint4 Pcg4d(uint4 value) {
  value = value * 1664525u + 1013904223u;
  value.x += value.y * value.w;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  value.w += value.y * value.z;
  value ^= value >> 16u;
  value.x += value.y * value.w;
  value.y += value.z * value.x;
  value.z += value.x * value.y;
  value.w += value.y * value.z;
  return value;
}

// Random's dimensions: a kind (DIM_*, shifted by 12) plus its index there, below 4096, given at the site. The frame is a
// lane of its own, never in the dimension: a linear seed of frame x stride + dimension gave the rays past 8 last frame's
// numbers. Path ids (PathRadiance's `path`): a bounce path's 0-15, a reflection sample's 16-31, the reflections'
// reservoir texel's 32, the paths' probe's rays 33 on (up to 94 rays); a path's vertex numbers at path id x 32 + vertex x 2
// (+ 1: a second number; vertices 0-8).
static const uint DIM_PATH_DIRECTION = 1u << 12;     // rt_path.hlsli PathRadiance: a vertex's next direction
static const uint DIM_PATH_THROUGH = 2u << 12;       // a vertex's pass through a leaf or cloth
static const uint DIM_PATH_RELEARN = 3u << 12;       // a vertex's CACHE_RELEARN
static const uint DIM_PATH_LIGHTS = 4u << 12;        // a vertex's LocalLights picks (+ 0 / 1)
static const uint DIM_FIRST_DIRECTION = 5u << 12;    // PathTraceTexel: a path's first direction (path x 2 + 0 / 1)
static const uint DIM_FIRST_MERGE = 6u << 12;        // its sample into the reservoir (path x 2)
static const uint DIM_BAND_JITTER = 7u << 12;        // the sky rays' band jitter (+ 1: free; was SKY_TURN_WHITE's)
static const uint DIM_HISTORY_MERGE = 8u << 12;      // last frame's reservoir merged
static const uint DIM_PROBE_DIRECTION = 9u << 12;    // ProbeTexel: a ray's direction (ray x 2 + 0 / 1)
static const uint DIM_PROBE_LIGHTS = 10u << 12;      // its LocalLights picks (ray x 2 + 0 / 1)
static const uint DIM_REUSE_OWN = 11u << 12;         // ReuseTexel: its own reservoir merged
static const uint DIM_REUSE_NEIGHBOUR = 12u << 12;   // a neighbour's angle, radius (neighbour x 2 + 0 / 1)
static const uint DIM_REUSE_MERGE = 13u << 12;       // a neighbour's reservoir merged (neighbour)
static const uint DIM_REUSE_LIGHT = 14u << 12;       // a local light picked (0), a point of its disk (1, 2)
static const uint DIM_TEXEL_DIRECTION = 15u << 12;   // ReflectReservoirTexel: its direction (0 / 1)
static const uint DIM_TEXEL_MERGE = 16u << 12;       // its sample (0), last frame's reservoir (1) merged
static const uint DIM_GGX = 17u << 12;               // ReflectPixel: a sample's direction (redraw x 32 + sample x 2 + 0 / 1)
static const uint DIM_REFLECT_CHOICE = 18u << 12;    // the rays' light or the bounce's reservoir
static const uint DIM_REFLECT_NEIGHBOUR = 19u << 12; // a neighbour's angle, radius (neighbour x 2 + 0 / 1)
static const uint DIM_REFLECT_MERGE = 20u << 12;     // a neighbour's reservoir merged (index)
static const uint DIM_SEEN_LIGHTS = 21u << 12;       // HitLight's SeenDiffuseLight picks (0 / 1): lanes the hit's bits, no frame
static const uint DIM_SUN_DISK = 22u << 12;          // rt_trace: a ray's point of the sun's disk (ray x 2 + 0 / 1)
                                                     // under RR its spots' turn (+ 2048)
static const uint DIM_AO_JITTER = 23u << 12;         // rt_trace: Ray-Traced AO's band jitter (+ 1: AO_TURN_WHITE)
static const uint DIM_LIGHT_DISK = 24u << 12;        // rt_lights: a ray's point of a light's disk (light x 16 + ray x 2 + 0 / 1)
                                                     // under RR its X20 threshold (+ 2048 + light) and turn (+ 2176)
static const uint DIM_LIGHT_IMPORTANCE = 25u << 12;  // rt_lights: the importance picks' start (lanes the 8 x 8 block's)
static const uint DIM_FOG_JITTER = 26u << 12;        // rt_fog: the points' jitter
static const uint DIM_FOG_LIGHT = 27u << 12;         // rt_fog: a point's light pick (point)
static const uint DIM_BOUNCE_DIRECTION = 28u << 12;  // rt_bounce: a ray's direction (ray x 2 + 0 / 1)
static const uint DIM_SHARC_PICK = 29u << 12;        // rt_sharc_update: the block's texel (0 / 1)
static const uint DIM_SHARC_FIRST = 30u << 12;       // its first direction (0 / 1)
static const uint DIM_SHARC_HIT = 31u << 12;         // a vertex's SharcUpdateHit (vertex x 2)
static const uint DIM_SHARC_DIRECTION = 32u << 12;   // a vertex's next direction (vertex x 2 + 0 / 1)
static const uint DIM_SHARC_LIGHTS = 33u << 12;      // a vertex's LocalLights picks (vertex x 2 + 0 / 1)
static const uint DIM_CACHE_LIGHTS = 34u << 12;      // rt_cache_fill: a cell's SeenDiffuseLight picks (0 / 1)
static const uint DIM_RTXDI_GI_SPATIAL = 35u << 12;  // ReuseTexel's RTXDI GI contest: its RTXDI sampler's seed (Pcg4d lane .y)
static const uint DIM_REGIR_BUILD = 36u << 12;       // rt_regir_presample: a ReGIR cell slot's RTXDI sampler (lanes the slot's)
// Path-Traced Torch Light's RTXDI samplers (PT DI step 4c; Pcg4d lane .y, rt_rtxdi_bridge.hlsli RabSampler): a pixel's
// in each of its passes (rt_di_shade draws none: its final ray goes to the reservoir's point).
static const uint DIM_DI_INITIAL = 37u << 12;   // rt_di_initial: its candidates and the pick
static const uint DIM_DI_TEMPORAL = 38u << 12;  // rt_di_temporal
static const uint DIM_DI_SPATIAL = 39u << 12;   // rt_di_spatial
static const uint DIM_DI_SPATIOTEMPORAL = 40u << 12;  // rt_di_spatiotemporal (the fused variant: its temporal tries and neighbours)
static const uint DIM_SUBSAMPLE = 41u << 12;  // PathTraceTexel's CONTROL_SUBSAMPLE coin (U0r, unified_pt.md A2.3 row 20)
// The unified mode's GI (U3, A2.3: the next free kinds; its -D UNIFIED_PT twins only):
// ReuseNeighbourTexel's paired transform a frame (lanes 0, 0, frame: one for every texel; item 4).
static const uint DIM_PAIR_FRAME = 42u << 12;
// PathTraceTexel's hashed history permutation (lanes the 2 x 2 block taken, frame; item 5).
static const uint DIM_GI_PERMUTE = 43u << 12;
// PathTraceTexel's RTXDI temporal search start (R-1849 arm 1, UNIFIED_RTXDI_TEMPORAL_SEARCH; lanes the texel, frame).
static const uint DIM_GI_TEMPORAL_SEARCH = 44u << 12;
// Torch Light in Path-Traced GI's ReGIR picks (rt_path.hlsli TorchLight): its caller's seed with the kind moved up by this,
// so each caller's kind k takes kind k + 64 of its own (every kind above stays below 64).
static const uint TORCH_KIND_SHIFT = 64u << 12;

// A number in [0, 1) of lanes (x, y, frame, dimension): pcg4d's lane .y (the reference's RefRandom reads lane .x, a
// stream of its own).
float Random(uint4 lanes) {
  return (float)(Pcg4d(lanes).y >> 8) * (1.f / 16777216.f);
}

// A cosine-weighted direction around `normal`.
float3 CosineDirection(float3 normal, float u, float v) {
  const float3 helper = (abs(normal.y) < 0.999f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f);
  const float3 tangent = normalize(cross(helper, normal));
  const float3 bitangent = cross(normal, tangent);
  const float radius = sqrt(u);
  const float angle = 6.2831853f * v;
  return normalize(tangent * (radius * cos(angle)) + bitangent * (radius * sin(angle)) + normal * sqrt(saturate(1.f - u)));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_HLSLI_
