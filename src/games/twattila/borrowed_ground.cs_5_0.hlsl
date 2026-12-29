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
// - Torches: the path traced ones in their two parts, as the helper hands them over (dlaa_bridge.h RT_DI_PARTS).
// - Reflection: the rays', else the game's environment as its reflection pass reads it (shaders/ssr00_0x66006BEA.ps_5_0.hlsl:158-202, :366-379;
//   ssr_environment.hlsli), under NVIDIA's or AMD's screen-space reflections the sky filtered by roughness. Unified path tracing hands its diffuse and its specular light over in the pictures of the bounce and the reflection,
//   the sun and torches it takes along by their own: the same program.
//   With the game's Screen Space Reflections off that pass is not drawn, and the sun draw lays the environment itself: then in its form.
// Left out, no light on the ground: the campaign's painted overlay and shroud. Not in it either: what that pass's own march over the screen met
// (:218-363; the environment stands there too), and its two blurs over up to 9 pixels each way, the wider the rougher; each pixel here has its own
// way's. Before that pass has drawn, the sun draw's cube, above the horizon alone.
// The lent normal is turned to the side of the drawn triangle that is seen, as the thing's own is (borrowed_light.ps_4_0.hlsl) [NV: RTX Remix a437ee8
// surface_interaction.slangh:282, :422-424: every surface's, "Do not flip based on view vector!"]: the game draws both sides of a leaf or a cloth
// with one normal. The light stays the one the game puts there, which it works out with the normal as it is.
#define LIGHT_BOUNCE_RESOLVED
#define LIGHT_BOUNCE_DIRECTIONAL
#include "./light_bounce.hlsli"
#define BounceDiffuseAlbedo(texel) 1.f  // the bounce alone: who borrows it brings the colour
#define main GroundBounce
#include "./light_bounce_apply.hlsli"
#undef main
#undef BounceDiffuseAlbedo
#include "./forward_surface.hlsli"
#include "./game_ambient.hlsli"
#include "./material_shine.hlsli"
#include "./rr_specular.hlsli"
#include "./ssr_environment.hlsli"
#include "./tw_sun_light.hlsli"
#include "./dlaa_helper/rt_surface_normal.hlsli"

// What the ground does not have is unbound and reads 0.
Texture2D<float4> places : register(t60);       // rt_positions': xyz from the eye, w the distance (0: the sky), at the frame's trace
Texture2D<float4> sun : register(t61);          // rt_sun.cs_5_0.hlsl's
Texture2D<float> sun_occlusion : register(t62);  // t49 to t51 of the ground's sun draw (screen_space_shadows.hpp)
Texture2D<float4> sun_tint : register(t63);
Texture2D<float2> ambient_rule : register(t64);  // x: the game's ambient light taken out, y: its occlusion in the multi-bounce form
Texture2D<float> ambient_occlusion : register(t65);
Texture2D<float> reflection_occlusion : register(t66);  // t46 of the reflection pass's draw (rt_reflection.hlsli)
Texture2D<float4> reflection : register(t67);   // dlaa_bridge.h rt_reflection
Texture2D<float3> torches[2] : register(t68);   // rt_di_composite_parts.ps_5_0.hlsl's; with GROUND_TORCHES_SHINE rt_di_composite.ps_5_0.hlsl's
Texture2D<uint> material : register(t70);       // the stencil's byte
Texture2D<uint> faces : register(t71);          // dlaa_bridge.h rt_geo_normal: the drawn triangles' own normals, on the side that is seen
Texture2D<float2> shine_table : register(t72);  // shine_table.cs_5_0.hlsl's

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

cbuffer sun_draw_lighting : register(b4)  // of the ground's sun draw's lighting_VS_PS
{
  uint apply_environment_specular;  // not 0: that draw lays the environment on, as the game does without its reflection pass
}

// borrowed_ground.hpp's.
static const uint GROUND_BOUNCE = 1u;            // the Light Bounce's of this frame is on the ground
static const uint GROUND_REFLECTED_WHOLE = 2u;   // the rays' reflections are there at every roughness
static const uint GROUND_TORCHES_SHINE = 4u;     // the torches' pictures hold their shine alone: the bounce brings the rest
static const uint GROUND_REFLECTED = 8u;         // the rays' reflections are there
static const uint GROUND_REFLECTED_LOBE = 16u;   // Squared Lobe: their limit is GlossRoughness's (rt_reflection.hlsli RtTracedHere)
static const uint GROUND_ENVIRONMENT = 32u;      // the reflection pass has drawn: its cube, its map and its numbers are bound
static const uint GROUND_REFLECTION_OCCLUSION = 64u;  // with an occlusion of its own: the game's leaves its environment alone then
static const uint GROUND_PLAIN_SKIN = 128u;      // the game's shadows are off: its skins take the plain occlusion on the ambient light
static const uint GROUND_FILTERED_SKY = 256u;    // that pass's cube is the sky filtered by roughness (rt_reflection.hlsli RtFilteredSky)
static const uint GROUND_NVIDIA_SHINE = 512u;    // and Shine on Rough Surfaces lays NVIDIA's strength on it (rt_reflection.hlsli RtNvidiaShine)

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
  float3 lent_normal = normal;
  [branch]
  if (lit) {
    const uint face = faces.Load(pixel);
    float3 side;
    [branch]
    if (face != 0u && face < FORWARD_FACE_MARKS) {
      side = ForwardOctahedron(face);
    } else {
      // None: from the neighbours' places, as every pass of the helper takes it (dlaa_helper/rt_camera.hlsli SurfaceNormal).
      const float3 right = float3(pixel_ways[0].x, pixel_ways[1].x, pixel_ways[2].x);
      const float3 down = float3(pixel_ways[0].y, pixel_ways[1].y, pixel_ways[2].y);
      const float3 forward = cross(right, down);
      const float4 rows[4] = {float4(right, 0.f), float4(-down, 0.f), (float4)0.f,
                              float4(forward / dot(forward, float3(pixel_ways[0].z, pixel_ways[1].z, pixel_ways[2].z)), 0.f)};
      Neighbours neighbours;
      neighbours.left = places.Load(pixel - int3(1, 0, 0));
      neighbours.right = places.Load(pixel + int3(1, 0, 0));
      neighbours.above = places.Load(pixel - int3(0, 1, 0));
      neighbours.below = places.Load(pixel + int3(0, 1, 0));
      neighbours.left_2 = places.Load(pixel - int3(2, 0, 0));
      neighbours.right_2 = places.Load(pixel + int3(2, 0, 0));
      neighbours.above_2 = places.Load(pixel - int3(0, 2, 0));
      neighbours.below_2 = places.Load(pixel + int3(0, 2, 0));
      side = SurfaceNormalBy(pixel.xy, int2(view_size), place, neighbours, rows, 0.f);
    }
    lent_normal = (dot(side, place.xyz) * dot(side, normal) > 0.f) ? -normal : normal;

    const float reflectance = skin ? 0.f : surface.channel_2.w;
    const float3 way = normalize(place.xyz);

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
    // As the sun draws' patch takes it (screen_space_shadows.hpp PatchAmbient): the skin's colour as it is, the others' squared and without metal.
    const float3 colour = skin ? BounceLoad(gbuffer_colour, pixel.xy).rgb : BounceDiffuseAlbedo(pixel.xy);
    const bool bounces = !skin || (ground_flags & GROUND_PLAIN_SKIN) == 0u;
    const float2 rule = ambient_rule.Load(int3(0, 0, 0));
    const float3 open = (bounces && rule.y > 0.f && occlusion > 0.001f) ? occlusion / (1.f - colour * (1.f - occlusion)) : occlusion;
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
    // The matte light without the ground's colour, the shine with its own reflectivity [NV: composite_alpha_blend.comp.slang:52-70].
    shine += torches[1].Load(pixel);
    if ((ground_flags & GROUND_TORCHES_SHINE) != 0u) {
      shine += torches[0].Load(pixel);
    } else {
      diffuse += torches[0].Load(pixel);
    }
    ForwardSurface mirror = (ForwardSurface)0;
    mirror.normal = normal;
    mirror.roughness = 1.f - surface.channel_1.w;
    mirror.reflectance = surface.channel_2.w;
    mirror.specular = surface.channel_3.rgb;
    [branch]
    if (surface.model == TW_POINT_LIGHT_SLM && (ground_flags & GROUND_ENVIRONMENT) == 0u && apply_environment_specular != 0u) {
      // The sun draw's form (0xC64DB947, late_combine.ps_5_0.hlsl): the cube at a level of the roughness, all of the mirrored way, under its occlusion.
      shine += t_environment.SampleLevel(s_linear_clamp, reflect(way, normal), mirror.roughness * 8.f).rgb * occlusion * ForwardGameShine(mirror, way);
    } else if ((stencil & 15u) == TW_POINT_LIGHT_SLM) {
      // As the game's reflection pass lays them on (shaders/reflections_blur_y_0xEAF8F13B.ps_4_0.hlsl): the standard model alone.
      const float4 traced = reflection.Load(pixel);
      [branch]
      if (traced.a > 1.75f) {  // dlaa_bridge.h RT_REFLECTION_MATERIAL: the material is in it
        shine += traced.rgb;
      } else {
        const bool traced_here = ((ground_flags & GROUND_REFLECTED_WHOLE) != 0u) ? (traced.a > 0.5f)
                                 : ((ground_flags & GROUND_REFLECTED) != 0u && (((ground_flags & GROUND_REFLECTED_LOBE) != 0u) ? GlossRoughness(surface.channel_1.w) : mirror.roughness) <= 0.75f);
        const float share = traced_here ? saturate(traced.a) : 0.f;
        float3 mirrored = reflect(way, normal);
        [flatten]
        if ((ground_flags & GROUND_ENVIRONMENT) == 0u) mirrored.y = max(mirrored.y, 0.f);
        const float open_sky = ((ground_flags & GROUND_REFLECTION_OCCLUSION) != 0u) ? 1.f - (occlusion_strength * (1.f - reflection_occlusion.Load(pixel))) : (traced_here ? 1.f : occlusion);
        const float3 at = eye + place.xyz;
        float3 environment;
        float3 strength = ForwardGameShine(mirror, way);
        [branch]
        if ((ground_flags & GROUND_FILTERED_SKY) != 0u) {
          environment = Environment(mirrored, at, GlossRoughness(surface.channel_1.w));
          // As the second blur lays it on (ssr_nvidia.hlsli SsrNvidiaShine).
          [branch]
          if ((ground_flags & GROUND_NVIDIA_SHINE) != 0u) {
            strength = MaterialShineOfFiltered(ForwardF0(mirror), shine_table.SampleLevel(s_linear_clamp, float2(saturate(dot(normal, -way)), GlossRoughness(surface.channel_1.w)), 0.f));
          }
        } else {
          // The game's own keep the map's white where it painted no land (ssr00).
          const float3 above = t_environment.SampleLevel(s_linear_clamp, float3(mirrored.x, max(mirrored.y, 0.f), mirrored.z), 0.f).rgb;
          const float3 map = t_terrain.SampleLevel(s_linear_clamp, MapPlace(at), 0.f).rgb;
          environment = lerp(above, SunlitGround(map * map), saturate(-mirrored.y));
        }
        shine += lerp(environment * open_sky, traced.rgb, share) * strength;
      }
    }
  }
  ground_depth[id.xy] = depth;
  ground_normal[id.xy] = float4(lent_normal, 0.f);
  ground_diffuse[id.xy] = float4(diffuse, lit ? 1.f : 0.f);
  ground_shine[id.xy] = float4(shine, 0.f);
}
