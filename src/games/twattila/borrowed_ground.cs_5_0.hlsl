/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light on the ground that half see-through things borrow (borrowed_light.ps_4_0.hlsl t100 to t103, borrowed_ground.hpp), made once a
// frame behind the last of the ground's own light: the diffuse light on it without its colour, and what it reflects with its own reflectivity
// in it [NV: RTX Remix a437ee8 composite_alpha_blend.comp.slang:49-86]. Remix keeps both apart from the path tracer on; the game adds them up
// at each of its draws, so they are worked out again here, from what those very draws read. For every pixel
//   its diffuse colour x diffuse + shine = the light the game's buffer holds of it.
// - Sun: the game's own form (tw_sun_light.hlsli) x the visibility and the tint its sun draw read, the light through smoke among them.
// - Sky and bounce: the rays' bounce as the ground gets it (light_bounce_apply.hlsli), and the game's ambient light where they do not bring it.
// - Torches: the path traced ones, one sum for both parts (below).
// - Reflection: the rays', else the game's environment as its reflection pass reads it (shaders/ssr00_0x66006BEA.ps_5_0.hlsl:155-198, :395-403;
//   ssr_environment.hlsli). Unified path tracing hands its diffuse and its specular light over in the pictures of the bounce and the reflection,
//   the sun and torches it takes along by their own: the same program.
// Left out, no light on the ground: the campaign's painted overlay and shroud. Not in it either: that pass's two blurs of the environment over up to
// 9 pixels each way, the wider the rougher; each pixel here has its own way's. Before that pass has drawn, the sun draw's cube, above the horizon alone.
#define LIGHT_BOUNCE_RESOLVED
#define LIGHT_BOUNCE_DIRECTIONAL
static float ground_diffuse_rule = 0.f;  // the pixel's: 1 the skin model
#define BOUNCE_DIFFUSE_RULE(texel) ground_diffuse_rule
#include "./light_bounce.hlsli"
#define BounceDiffuseAlbedo(texel) 1.f  // the bounce alone: who borrows it brings the colour
#define main GroundBounce
#include "./light_bounce_apply.hlsli"
#undef main
#undef BounceDiffuseAlbedo
#include "./forward_surface.hlsli"
#include "./game_ambient.hlsli"
#include "./rr_specular.hlsli"
#include "./ssr_environment.hlsli"
#include "./tw_sun_light.hlsli"

// What the ground does not have is unbound and reads 0.
Texture2D<float4> places : register(t60);       // rt_positions': xyz from the eye, w the distance (0: the sky), at the frame's trace
Texture2D<float4> sun : register(t61);          // rt_sun.cs_5_0.hlsl's
Texture2D<float> sun_occlusion : register(t62);  // t49 to t51 of the ground's sun draw (screen_space_shadows.hpp)
Texture2D<float4> sun_tint : register(t63);
Texture2D<float2> ambient_rule : register(t64);  // x: the game's ambient light taken out, y: its occlusion in the multi-bounce form
Texture2D<float> ambient_occlusion : register(t65);
Texture2D<float> reflection_occlusion : register(t66);  // t46 of the reflection pass's draw (rt_reflection.hlsli)
Texture2D<float4> reflection : register(t67);   // dlaa_bridge.h rt_reflection
Texture2D<float3> torches[2] : register(t68);   // rt_di_composite.ps_5_0.hlsl's
Texture2D<uint> material : register(t70);       // the stencil's byte

RWTexture2D<float> ground_depth : register(u0);
RWTexture2D<snorm float4> ground_normal : register(u1);
RWTexture2D<float4> ground_diffuse : register(u2);
RWTexture2D<float4> ground_shine : register(u3);

cbuffer borrowed_light : register(b13)  // borrowed_light.hpp Constants
{
  float4 pixel_ways[3];
  float2 view_depth;
  uint2 view_size;
  uint frame;
  uint ground_flags;
  uint asks_blue_noise;            // the search's alone
  float occlusion_strength;        // ssr00's SI.reflection_occlusion
  float3 eye;                      // the world's
}

// borrowed_ground.hpp's.
static const uint GROUND_BOUNCE = 1u;            // the Light Bounce's of this frame is on the ground
static const uint GROUND_REFLECTED_WHOLE = 2u;   // the rays' reflections are there at every roughness
static const uint GROUND_TORCHES_SHINE = 4u;     // the torches' pictures hold their shine alone: the bounce brings the rest
static const uint GROUND_REFLECTED = 8u;         // the rays' reflections are there
static const uint GROUND_REFLECTED_LOBE = 16u;   // Squared Lobe: their limit is GlossRoughness's (rt_reflection.hlsli RtTracedHere)
static const uint GROUND_ENVIRONMENT = 32u;      // the reflection pass has drawn: its cube, its map and its numbers are bound
static const uint GROUND_REFLECTION_OCCLUSION = 64u;  // with an occlusion of its own: the game's leaves its environment alone then

static const uint WATER_FLAG = 4u;  // channel 3's (aa_rr_guides_models.cs_5_0.hlsl)

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (any(id.xy >= view_size)) return;
  const int3 pixel = int3(id.xy, 0);
  const float depth = BounceDepth(pixel.xy);
  const float3 normal = BounceWorldNormal(pixel.xy);
  const float4 place = places.Load(pixel);
  const uint stencil = material.Load(pixel);
  TwPointLightSurface surface;
  surface.channel_1 = BounceLoad(gbuffer_normal, pixel.xy);
  surface.channel_2 = BounceLoad(gbuffer_colour, pixel.xy);
  surface.channel_3 = BounceLoad(gbuffer_constants, pixel.xy);
  surface.position = place.xyz;
  surface.model = stencil & 3u;
  const bool skin = surface.model == TW_POINT_LIGHT_SKIN;
  // The sky, what the game leaves unlit and water have no light to lend, nor has a pixel the game drew over since the trace: its G-buffer and
  // the rays' answers are of what lies behind. Its depth is then more than 16 steps of 24 bits off [OURS OP-584: hers traces what it shows, so no
  // pixel is covered since; a moving draw's own depth may be 6 steps off (dlaa_helper/rt_positions.cs DrawnViewDepth)].
  const float3 on_pixel = float3(float2(id.xy) + 0.5f, 1.f);
  const float traced_depth = view_depth.y - (view_depth.x * length(float3(dot(pixel_ways[0].xyz, on_pixel), dot(pixel_ways[1].xyz, on_pixel), dot(pixel_ways[2].xyz, on_pixel))) / max(place.w, 1e-6f));
  const bool lit = (skin || (surface.model == TW_POINT_LIGHT_SLM && (uint(surface.channel_3.a * 255.f + 0.5f) & WATER_FLAG) == 0u))
                   && depth < 1.f && place.w > 0.f && abs(traced_depth - depth) <= 16.f / 16777216.f;
  float3 diffuse = 0.f;
  float3 shine = 0.f;
  [branch]
  if (lit) {
    const float reflectance = skin ? 0.f : surface.channel_2.w;
    const float3 way = normalize(place.xyz);
    ground_diffuse_rule = skin ? 1.f : 0.f;

    // The sun's two parts out of its one form: a white pixel without a highlight, a black one with it. The game takes the larger of highlight
    // and reflectance from the diffuse light; who borrows takes the reflectance alone, so the rest of it stays here.
    const float4 sun_colour = sun.Load(int3(2, 0, 0));
    const float3 sun_direction = -sun.Load(int3(0, 0, 0)).xyz;
    TwPointLightSurface matte = surface;
    matte.channel_2.rgb = 1.f;
    if (skin) {
      matte.channel_2.w = 0.f;
    } else {
      matte.channel_3.rgb = 0.f;
    }
    surface.channel_2.rgb = 0.f;
    const TwSunLight matte_sun = TwSunLightParts(matte, sun_direction, sun_colour.rgb / sun_colour.w, 0.f, sun_colour.w);
    const TwSunLight highlight = TwSunLightParts(surface, sun_direction, sun_colour.rgb / sun_colour.w, 0.f, sun_colour.w);
    const float3 visibility = (1.f - sun_occlusion.Load(pixel)) * (1.f - sun_tint.Load(pixel).rgb);
    diffuse = (reflectance < 1.f) ? (matte_sun.rest + matte_sun.lobe) / (1.f - reflectance) * visibility : 0.f;
    shine = highlight.rest * visibility;

    const float occlusion = ambient_occlusion.SampleLevel(s_linear_clamp, on_pixel.xy / float2(view_size), 0.f);
    const float3 colour = BounceDiffuseAlbedo(pixel.xy);
    const float2 rule = ambient_rule.Load(int3(0, 0, 0));
    const float3 open = (!skin && rule.y > 0.f && occlusion > 0.001f) ? occlusion / (1.f - colour * (1.f - occlusion)) : occlusion;
    diffuse += GameAmbient(sun, normal) * open * ((1.f - rule.x) * (skin ? sun.Load(int3(5, 0, 0)).w : 1.f));
    [branch]
    if (skin) {
      // The sheen its shaders add from the same cube, opposite the mirror's way, stronger under the open sky (00D1F51E, its last 30 steps).
      const float edge = saturate(1.f + dot(way, normal));
      const float upward = max(normalize(normal + float3(0.f, 0.75f, 0.f)).y, 0.f);
      const float cube_scale = sun.Load(int3(4, 0, 0)).w;
      shine += GameAmbient(sun, -reflect(way, normal)) / cube_scale * (occlusion * 1.5f * edge * edge * upward * surface.channel_3.x * ((sun_colour.w < 1.f) ? 1.f : 0.65f));
    }
    [branch]
    if ((ground_flags & GROUND_BOUNCE) != 0u) {
      float4 bounce;
      GroundBounce(float4(on_pixel.xy, 0.f, 1.f), bounce);
      diffuse += bounce.rgb;
    }
    const float3 torch_light = torches[0].Load(pixel) + torches[1].Load(pixel);
    if ((ground_flags & GROUND_TORCHES_SHINE) != 0u) {
      shine += torch_light;
    } else {
      // [OURS OP-585: exactly Remix's two parts are not there, the helper hands the torches over as one sum (rt_di_shade.hlsl DiStore)] Both parts
      // are taken as of one light that falls on a colour and on a reflectivity, Ray Reconstruction's two guides of the pixel. Where both are
      // as good as 0 [NV: RTXPT 303b408 DenoisingGuidesBaker.hlsl:492-495] nothing says what falls there: the sum stays shine.
      const float3 f0 = skin ? surface.channel_2.www : surface.channel_2.w * surface.channel_3.rgb;
      const float3 reflectivity = RrSpecularAlbedo(f0, GlossRoughness(surface.channel_1.w), dot(way, normal));
      const float3 reflected = colour + reflectivity;
      const float3 arriving = (reflected >= 1e-4f) ? torch_light / max(reflected, 1e-4f) : 0.f;
      diffuse += arriving;
      shine += (reflected >= 1e-4f) ? arriving * reflectivity : torch_light;
    }
    // As the game's reflection pass lays them on (shaders/reflections_blur_y_0xEAF8F13B.ps_4_0.hlsl): the standard model alone.
    [branch]
    if ((stencil & 15u) == TW_POINT_LIGHT_SLM) {
      const float4 traced = reflection.Load(pixel);
      [branch]
      if (traced.a > 1.75f) {  // dlaa_bridge.h RT_REFLECTION_MATERIAL: the material is in it
        shine += traced.rgb;
      } else {
        ForwardSurface mirror = (ForwardSurface)0;
        mirror.normal = normal;
        mirror.roughness = 1.f - surface.channel_1.w;
        mirror.reflectance = surface.channel_2.w;
        mirror.specular = surface.channel_3.rgb;
        const bool traced_here = ((ground_flags & GROUND_REFLECTED_WHOLE) != 0u) ? (traced.a > 0.5f)
                                 : ((ground_flags & GROUND_REFLECTED) != 0u && (((ground_flags & GROUND_REFLECTED_LOBE) != 0u) ? GlossRoughness(surface.channel_1.w) : mirror.roughness) <= 0.75f);
        const float share = traced_here ? saturate(traced.a) : 0.f;
        float3 mirrored = reflect(way, normal);
        [flatten]
        if ((ground_flags & GROUND_ENVIRONMENT) == 0u) mirrored.y = max(mirrored.y, 0.f);
        const float open_sky = ((ground_flags & GROUND_REFLECTION_OCCLUSION) != 0u) ? 1.f - (occlusion_strength * (1.f - reflection_occlusion.Load(pixel))) : (traced_here ? 1.f : occlusion);
        shine += lerp(Environment(mirrored, eye + place.xyz) * open_sky, traced.rgb, share) * ForwardGameShine(mirror, way);
      }
    }
  }
  ground_depth[id.xy] = depth;
  ground_normal[id.xy] = float4(normal, 0.f);
  ground_diffuse[id.xy] = float4(diffuse, lit ? 1.f : 0.f);
  ground_shine[id.xy] = float4(shine, 0.f);
}
