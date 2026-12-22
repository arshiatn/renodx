// screen_space_shadows.hlsl cs: the sun's shadow mask, Bend's screen-space shadows (bend_sss_gpu.hlsli), with
// SSS_SHADOW_CASCADES (enable_shadows, shadows_hardware_gather_5_0) combined with the shadow cascades; written from the
// game's source (screen_space_shadows.hlsl, parallel_split_shadowing.hlsl, sm5shadows.hlsl 3x3 filter). sss00 / sss01;
// with SSS_PASSTHROUGH (screen-space shadows off) only the cascades, sss02.
// Render scale: the game builds the light coordinate and the dispatches for the full-size screen, the 3D
// passes draw into its top-left render scale part. The rays used full-size pixels over the rendered depth: shadows cast
// in the wrong direction and length (debug4: extra shadows over the cascades' at 33%). Now the rays stay in full-size
// pixels, read the rendered depth and write each rendered pixel once (bend_sss_gpu.hlsli "RenoDX"); the render size is
// the camera's g_viewport_dimensions (patched by the add-on). At full size the same as the game's.
// Samples (v20, the Shadow samples row): the game's 120 x 2^0-5, up to 3840 (v25; pixels of reach: 120 at 4K
// reach half as far as at 1080p), at run time (bend_sss_gpu.hlsli's loops); SAMPLE_COUNT, the most, sizes groupshared.
#include "../shared.h"

#define WAVE_SIZE           64
#define SAMPLE_COUNT        3840
#define HARD_SHADOW_SAMPLES 8
#define FADE_OUT_SAMPLES    16
#define MAX_SHADOW_SPLITS   4

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float3 prev_camera_position : packoffset(c1);
  float4x4 view : packoffset(c2);
  float4x4 projection : packoffset(c6);
  float4x4 view_projection : packoffset(c10);
  float4x4 prev_view_projection : packoffset(c14);
  float4x4 inv_view : packoffset(c18);
  float4x4 prev_inv_view : packoffset(c22);
  float4x4 inv_projection : packoffset(c26);
  float4x4 inv_view_projection : packoffset(c30);
  float4 camera_near_far : packoffset(c34);
  float time_in_sec : packoffset(c35);
  float prev_time_in_sec : packoffset(c35.y);
  float g_texel_offset : packoffset(c35.z);
  float2 g_inverse_focal_length : packoffset(c36);
  float g_vertical_fov : packoffset(c36.z);
  float4 screen_size : packoffset(c37);
  float4 g_viewport_dimensions : packoffset(c38);
  float2 g_viewport_origin : packoffset(c39);
  float4 g_render_target_dimensions : packoffset(c40);
}

#ifdef SSS_SHADOW_CASCADES
cbuffer shadowmap_PS : register(b1)
{
  float4 g_vHardShadowBufferSize : packoffset(c0);
  float4x4 g_amHardSplit[MAX_SHADOW_SPLITS] : packoffset(c1);
  float2 g_fFadeRange : packoffset(c17);
  float g_sample_bias : packoffset(c17.z);
  float g_iSplitCount : packoffset(c17.w);
  float3 g_shadow_light_direction : packoffset(c18);
  float g_split_distances[MAX_SHADOW_SPLITS + 1] : packoffset(c19);
}

cbuffer sss : register(b2)
{
  float g_sss_surface_thickness : packoffset(c0);
  float g_sss_bilinear_threshold : packoffset(c0.y);
  float g_sss_shadow_contrast : packoffset(c0.z);
  float4 g_sss_light_coordinate : packoffset(c1);
  int2 g_sss_wave_offset : packoffset(c2);
}

SamplerComparisonState sShadowBuffer_SM50 : register(s0);
SamplerState s_sss_depth : register(s1);
Texture2DArray g_tShadowBuffer_SM50 : register(t0);
Texture2D<float4> gbuffer_colour_texture : register(t1);
Texture2D<float4> gbuffer_readable_depth_texture : register(t2);
Texture2D<float> t_sss_depth : register(t3);
RWTexture2D<unorm float> t_rw_shadow : register(u0);
#else
cbuffer sss : register(b1)
{
  float g_sss_surface_thickness : packoffset(c0);
  float g_sss_bilinear_threshold : packoffset(c0.y);
  float g_sss_shadow_contrast : packoffset(c0.z);
  float4 g_sss_light_coordinate : packoffset(c1);
  int2 g_sss_wave_offset : packoffset(c2);
}

SamplerState s_sss_depth : register(s0);
Texture2D<float> t_sss_depth : register(t0);
RWTexture2D<unorm float> t_rw_shadow : register(u0);
#endif

#ifndef SSS_PASSTHROUGH
// No block skip here: an RTX 5090 at 4K was slower with it in 7 of 8 rows (night 12-04 T2, 120-3840 samples, +0.07 to
// +0.31 ms). The test's skip-logic builds (tw_screen_space_shadows case 14) keep it: BEND_SSS_TEST_SHOGUN2_SKIP.
#if !defined(BEND_SSS_TEST_SHOGUN2_SKIP) && !defined(BEND_SSS_NO_SKIP)
#define BEND_SSS_NO_SKIP
#endif
#include "../../twattila/bend_sss_gpu.hlsli"
#endif
#include "../../twattila/pcss.hlsli"

#ifdef SSS_SHADOW_CASCADES
// sm5shadows.hlsl, verbatim //////////////////////////////////////////////////////////////////////////////////////////
#define FILTER_SIZE ( 3 )
#define GS          ( FILTER_SIZE )
#define GS2         ( FILTER_SIZE / 2 )

static const float fWeightHard[3][3] = 
                 { { 1,2,1 }, 
			       { 2,3,2 },
			       { 1,2,1 },
			       };
			       
// Precalculating the sum of the weightsoft filter helps reduce compilation time
#define PRECOMPUTED_WEIGHTSOFT_SUM 15.0

// Using a macro for the GetWeight() function speeds up compilation time
#define GetWeight( iRow, iCol ) ( fWeightHard[iRow][iCol] )

//--------------------------------------------------------------------------------------
// Returns filtered shadows using SM5.0
//--------------------------------------------------------------------------------------
float DynamicShadowFiltered_3x3( float3 tc, float4 shadow_buffer_size, Texture2DArray t_shadow_buffer, int split_index)
{
    float4 s = (0.0).xxxx;
    uint   uFullDot=0;
    float  fAccumulatedShadow=0.0;
    float2 stc = ( shadow_buffer_size.xy * tc.xy ) + float2( 0.5, 0.5 );
    float2 tcs = floor( stc );
    float2 fc;
    int    row;
    int    col;
    float  w = 0.0;
    float4 v1[ GS2 + 1 ];
    float2 v0[ GS2 + 1 ];
    fc.xy = stc - tcs;
    tc.xy = tcs / shadow_buffer_size.xy;

#ifndef PRECOMPUTED_WEIGHTSOFT_SUM
    [unroll]
    for( row = 0; row < GS; ++row )
    {
        [unroll]
        for( col = 0; col < GS; ++col )
        {
            w += GetWeight( row, col );
        }
    }
#else
    w = PRECOMPUTED_WEIGHTSOFT_SUM;
#endif

    [unroll]
    for( row = -GS2; row <= GS2; row += 2 )
    {
        [unroll]
        for( col = -GS2; col <= GS2; col += 2 )
        {
	        // Fetch 4 depth comparison results
            v1[(col+GS2)/2] = t_shadow_buffer.GatherCmpRed( sShadowBuffer_SM50, float3(tc.xy, split_index), tc.z, int2( col, row ) );
	        
            if( col == -GS2 )
            {
                s[uFullDot++] = ( 1 - fc.y ) * ( v1[0].w * ( GetWeight( row+GS2, col+GS2 ) - GetWeight( row+GS2, col+GS2 ) * fc.x ) + 
                                     v1[0].z * ( fc.x * ( GetWeight( row+GS2, col+GS2 ) - GetWeight( row+GS2, col+GS2+1 ) ) +  GetWeight( row+GS2, col+GS2+1 ) ) );
                s[uFullDot++] = (     fc.y ) * ( v1[0].x * ( GetWeight( row+GS2, col+GS2 ) - GetWeight( row+GS2, col+GS2 ) * fc.x ) + 
                                     v1[0].y * ( fc.x * ( GetWeight( row+GS2, col+GS2 ) - GetWeight( row+GS2, col+GS2+1 ) ) +  GetWeight( row+GS2, col+GS2+1 ) ) );
                                     
                if (uFullDot==4)
                {
                    fAccumulatedShadow += dot(s,(1.0).xxxx);
                    uFullDot = 0;
                }
                    
                if( row > -GS2 )
                {
                    s[uFullDot++] = ( 1 - fc.y ) * ( v0[0].x * ( GetWeight( row+GS2-1, col+GS2 ) - GetWeight( row+GS2-1, col+GS2 ) * fc.x ) + 
                                        v0[0].y * ( fc.x * ( GetWeight( row+GS2-1, col+GS2 ) - GetWeight( row+GS2-1, col+GS2+1 ) ) +  GetWeight( row+GS2-1, col+GS2+1 ) ) );
                    s[uFullDot++] = (     fc.y ) * ( v1[0].w * ( GetWeight( row+GS2-1, col+GS2 ) - GetWeight( row+GS2-1, col+GS2 ) * fc.x ) + 
                                        v1[0].z * ( fc.x * ( GetWeight( row+GS2-1, col+GS2 ) - GetWeight( row+GS2-1, col+GS2+1 ) ) +  GetWeight( row+GS2-1, col+GS2+1 ) ) );
                                        
                    if (uFullDot==4)
                    {
                        fAccumulatedShadow += dot(s,(1.0).xxxx);
                        uFullDot = 0;
                    }                                        
                }
            }
            else if( col == GS2 )
            {
                s[uFullDot++] = ( 1 - fc.y ) * ( v1[GS2].w * ( fc.x * ( GetWeight( row+GS2, col+GS2-1 ) - GetWeight( row+GS2, col+GS2 ) ) + GetWeight( row+GS2, col+GS2 ) ) + 
                                     v1[GS2].z * fc.x * GetWeight( row+GS2, col+GS2 ) );
                s[uFullDot++] = (     fc.y ) * ( v1[GS2].x * ( fc.x * ( GetWeight( row+GS2, col+GS2-1 ) - GetWeight( row+GS2, col+GS2 ) ) + GetWeight( row+GS2, col+GS2 ) ) + 
                                     v1[GS2].y * fc.x * GetWeight( row+GS2, col+GS2 ) );
                                     
                if (uFullDot==4)
                {
                    fAccumulatedShadow += dot(s,(1.0).xxxx);
                    uFullDot = 0;
                }
                
                if( row > -GS2 )
                {
                    s[uFullDot++]= ( 1 - fc.y ) * ( v0[GS2].x * ( fc.x * ( GetWeight( row+GS2-1, col+GS2-1 ) - GetWeight( row+GS2-1, col+GS2 ) ) + GetWeight( row+GS2-1, col+GS2 ) ) + 
                                        v0[GS2].y * fc.x * GetWeight( row+GS2-1, col+GS2 ) );
                    s[uFullDot++]= (     fc.y ) * ( v1[GS2].w * ( fc.x * ( GetWeight( row+GS2-1, col+GS2-1 ) - GetWeight( row+GS2-1, col+GS2 ) ) + GetWeight( row+GS2-1, col+GS2 ) ) + 
                                        v1[GS2].z * fc.x * GetWeight( row+GS2-1, col+GS2 ) );
                                        
                    if (uFullDot==4)
                    {
                        fAccumulatedShadow += dot(s,(1.0).xxxx);
                        uFullDot = 0;
                    }
                }
            }
            else
            {
                s[uFullDot++] = ( 1 - fc.y ) * ( v1[(col+GS2)/2].w * ( fc.x * ( GetWeight( row+GS2, col+GS2-1 ) - GetWeight( row+GS2, col+GS2+0 ) ) + GetWeight( row+GS2, col+GS2+0 ) ) +
                                     v1[(col+GS2)/2].z * ( fc.x * ( GetWeight( row+GS2, col+GS2-0 ) - GetWeight( row+GS2, col+GS2+1 ) ) + GetWeight( row+GS2, col+GS2+1 ) ) );
                s[uFullDot++] =(     fc.y ) * ( v1[(col+GS2)/2].x * ( fc.x * ( GetWeight( row+GS2, col+GS2-1 ) - GetWeight( row+GS2, col+GS2+0 ) ) + GetWeight( row+GS2, col+GS2+0 ) ) +
                                     v1[(col+GS2)/2].y * ( fc.x * ( GetWeight( row+GS2, col+GS2-0 ) - GetWeight( row+GS2, col+GS2+1 ) ) + GetWeight( row+GS2, col+GS2+1 ) ) );
                if (uFullDot==4)
                {
                    fAccumulatedShadow += dot(s,(1.0).xxxx);
                    uFullDot = 0;
                }
                
                if( row > -GS2 )
                {
                    s[uFullDot++] = ( 1 - fc.y ) * ( v0[(col+GS2)/2].x * ( fc.x * ( GetWeight( row+GS2-1, col+GS2-1 ) - GetWeight( row+GS2-1, col+GS2+0 ) ) + GetWeight( row+GS2-1, col+GS2+0 ) ) +
                                        v0[(col+GS2)/2].y * ( fc.x * ( GetWeight( row+GS2-1, col+GS2-0 ) - GetWeight( row+GS2-1, col+GS2+1 ) ) + GetWeight( row+GS2-1, col+GS2+1 ) ) );
                    s[uFullDot++] = (     fc.y ) * ( v1[(col+GS2)/2].w * ( fc.x * ( GetWeight( row+GS2-1, col+GS2-1 ) - GetWeight( row+GS2-1, col+GS2+0 ) ) + GetWeight( row+GS2-1, col+GS2+0 ) ) +
                                        v1[(col+GS2)/2].z * ( fc.x * ( GetWeight( row+GS2-1, col+GS2-0 ) - GetWeight( row+GS2-1, col+GS2+1 ) ) + GetWeight( row+GS2-1, col+GS2+1 ) ) );
                                        
                    if (uFullDot==4)
                    {
                        fAccumulatedShadow += dot(s,(1.0).xxxx);
                        uFullDot = 0;
                    }                                       
                }
            }
		    
		    if( row != GS2 )
            {
			    v0[(col+GS2)/2] = v1[(col+GS2)/2].xy;
            }
	    }
    }
    
    // Remaining shadows if any
    [unroll]
    for (uint i=0; i<uFullDot; i++)
    {
        fAccumulatedShadow += s[i];
    }

    return fAccumulatedShadow/w;
}

// parallel_split_shadowing.hlsl / sm5shadows.hlsl get_shadow_coverage (ENABLE_SHADOWS) ////////////////////////////////
// Shadow map stability (v31): normal_offset (the surface normal x texels; 0: the game's) moves the receiver
// off its surface by that many of this split's texels.
// Sun shadow softness (v63): contact-hardening shadows (pcss.hlsli) in place of the game's 3x3 filter, the
// sun SI.sun_shadow_softness degrees across, its disks turned by `shadow_rotation` (ShadowCascades: a still pattern, as
// DLSS and TAA smear one that moves; under Ray Reconstruction white noise [NV: DLSS-RR Integration Guide 3.5]).
// PCSS_MAX_TEXELS [OURS]: pcss.hlsli's 24 filter samples lie at most about 5 texels apart in a disk that wide; a wider one
// shows them one by one. The paper searches by the light's size without a limit, its samples unnamed.
static const float PCSS_MAX_TEXELS = 24.f;
static float shadow_rotation = 0.f;

float SampleShadowSplit(float4 world_position, float3 normal_offset, int split_index)
{
  if (split_index >= g_iSplitCount) return 1;

  const float4x4 split = g_amHardSplit[split_index];
  // The split's texel in world units: 1 / (its texture u per world unit (orthographic) x the map's size).
  const float texel_world = 1.f / (length(float3(split._m00, split._m10, split._m20)) * g_vHardShadowBufferSize.x);
  world_position.xyz += normal_offset * texel_world;
  float4 tc = mul(world_position, split);
  tc.xyz /= tc.w;
  if (any(tc.xyz < 0.0f) || any(tc.xyz > 1.0f)) return 1;
  [branch]
  if (SI.sun_shadow_softness > 0.f)
  {
    // World units per unit of the map's depth (orthographic).
    const float depth_world = 1.f / length(float3(split._m02, split._m12, split._m22));
    return PcssShadow(g_tShadowBuffer_SM50, sShadowBuffer_SM50, tc.xyz, split_index, g_vHardShadowBufferSize.xy, texel_world,
                      depth_world, tan(radians(SI.sun_shadow_softness * 0.5f)), PCSS_MAX_TEXELS, shadow_rotation);
  }
  return DynamicShadowFiltered_3x3(tc.xyz, g_vHardShadowBufferSize, g_tShadowBuffer_SM50, split_index);
}

float GetShadowCoverage(float4 world_position, float3 normal_offset, float clip_w)
{
  world_position.xyz -= g_shadow_light_direction * g_sample_bias;

  const float4 split_far_planes = float4(g_split_distances[1], g_split_distances[2], g_split_distances[3],
                                         g_split_distances[4]);
  const float4 beyond = clip_w.xxxx >= split_far_planes;
  const int split_index = floor(dot(beyond, beyond) + 0.5f);

  float shadow = SampleShadowSplit(world_position, normal_offset, split_index);
  const float split_length = g_split_distances[split_index + 1] - g_split_distances[split_index];
  if (split_index != g_iSplitCount - 1)
  {
    // Blend to the next split.
    const float blend_length = split_length * g_fFadeRange.x;
    const float blend_start = g_split_distances[split_index + 1] - blend_length;
    shadow = lerp(shadow, SampleShadowSplit(world_position, normal_offset, split_index + 1),
                  saturate((clip_w - blend_start) / blend_length));
  }
  else
  {
    // Blend out the last split.
    const float blendout_start = g_split_distances[split_index] + split_length * (1.0f - g_fFadeRange.y);
    shadow = lerp(shadow, 1.0f, saturate((clip_w - blendout_start) / (split_length * g_fFadeRange.y)));
  }
  return saturate(shadow);
}

// The world position at a rendered pixel, from the depth over the viewport (gbuffer.hlsl
// gbuffer_compute_view_port_world_position).
float3 WorldPositionAt(int2 pixel)
{
  const float depth = gbuffer_readable_depth_texture.Load(int3(pixel, 0)).x;
  const float2 center_tc = (pixel + 0.5f) * screen_size.zw;
  const float2 viewport_tc = (center_tc * g_render_target_dimensions.xy - g_viewport_origin) * g_viewport_dimensions.zw;
  const float4 clip = float4(viewport_tc * float2(2.f, -2.f) - float2(1.f, -1.f), depth, 1.f);
  const float4 world = mul(clip, inv_view_projection);
  return world.xyz / world.w;
}

// screen_space_shadows.hlsl ReadShadowMap: the cascades at a (rendered) pixel.
float ShadowCascades(float2 pixel_xy)
{
  uint2 size;
  gbuffer_colour_texture.GetDimensions(size.x, size.y);
  const int2 pixel = clamp(int2(floor(size * (pixel_xy + 0.5f) * screen_size.zw)), 0, int2(size) - 1);
  const float3 world_position = WorldPositionAt(pixel);
  shadow_rotation = (SI.shadow_noise_frame > 0.f) ? PcssReconstructedRotation(uint2(pixel), uint(SI.shadow_noise_frame))
                                                  : PcssRotation(float2(pixel), 0.f);

  // Shadow map stability (v31) [OURS: the two distances; the method is normal-offset shadows]: surfaces the sun grazes shadowed themselves in patches that change with the
  // camera (the filter reaches across the slope; shadow acne). The receiver moves off the surface along its normal
  // (from the neighbours' positions: on each axis the nearer one, not across depth edges; toward the camera) by half
  // or all the 3x3 filter's radius (about 1.5 texels), scaled by the sine between the normal and the sun.
  float3 normal_offset = 0.f;
  [branch]
  if (SI.shadow_map_stability >= 1.f)
  {
    const int2 last = int2(g_viewport_dimensions.xy) - 1;
    const float3 right = WorldPositionAt(min(pixel + int2(1, 0), last)) - world_position;
    const float3 left = world_position - WorldPositionAt(max(pixel - int2(1, 0), 0));
    const float3 down = WorldPositionAt(min(pixel + int2(0, 1), last)) - world_position;
    const float3 up = world_position - WorldPositionAt(max(pixel - int2(0, 1), 0));
    const float3 along_x = (dot(right, right) < dot(left, left)) ? right : left;
    const float3 along_y = (dot(down, down) < dot(up, up)) ? down : up;
    float3 normal = cross(along_x, along_y);
    normal *= rsqrt(max(dot(normal, normal), 1e-20f));  // 0 at the screen's edge (a neighbour clamped onto the pixel)
    normal *= (dot(normal, camera_position - world_position) < 0.f) ? -1.f : 1.f;
    const float sun_cosine = dot(normal, g_shadow_light_direction);
    const float texels = (SI.shadow_map_stability >= 2.f) ? 1.5f : 0.75f;
    normal_offset = normal * texels * sqrt(saturate(1.f - sun_cosine * sun_cosine));
  }

  return GetShadowCoverage(float4(world_position, 1), normal_offset, mul(float4(world_position, 1), view_projection).w);
}
#else
// No cascades (get_shadow_coverage without ENABLE_SHADOWS).
float ShadowCascades(float2 pixel_xy)
{
  return 1;
}
#endif

#ifndef SSS_PASSTHROUGH
// Attila's SSS Softness and Debug View (screen_space_shadows.hpp binds u1 only with either on): Bend's min with the cascades
// (its ReadShadowMap at each pixel it writes) gets 1, so the game's mask holds Bend's shadows alone; the cascades go to u1 (r)
// with the Screen Edge share (b: Attila's sss_debug, how much of the shadow's ray towards the sun leaves the screen before
// its length), and sss_soft_mask puts their min back at the first sun light draw. Off or u1 unbound: the game's. Softer
// Away from the Caster's extended versions (sss_distance*) write it in WriteExtended, the penumbra in g.
RWTexture2D<unorm float4> t_rw_sss_split : register(u1);
static float split_cascades = 1.f;
static float split_cut = 0.f;

float ReadShadowMap(float2 pixel_xy)
{
  const float cascades = ShadowCascades(pixel_xy);
  uint2 split_size;
  t_rw_sss_split.GetDimensions(split_size.x, split_size.y);
  if ((SI.sss_softness <= 0.f && SI.sss_debug_view <= 0.f && SI.sss_distance_softness <= 0.f) || split_size.x == 0u) return cascades;
  const float4 light = g_sss_light_coordinate;
  const float2 render_size = min(g_viewport_dimensions.xy, screen_size.xy);
  const float2 position = pixel_xy + 0.5f;
  const float2 towards = (light.xy - position) * light.w;
  const float samples = (float)(120 << clamp(int(SI.sss_samples), 0, 5));
  float cut = 0.f;
  if (dot(towards, towards) > 1e-6f)
  {
    const float2 direction = normalize(towards);
    // The ray's length on screen before an edge, along each axis.
    const float2 room = (direction > 0.f) ? (render_size - position) : position;
    const float2 reach = (abs(direction) > 1e-6f) ? room / abs(direction) : 1e9f;
    const float ray_length = (light.w > 0.f) ? min(samples, 0.5f * length(towards)) : samples;
    cut = saturate(1.f - min(reach.x, reach.y) / max(ray_length, 1.f));
  }
  split_cascades = cascades;
  split_cut = cut;
#ifndef BEND_SSS_EXTENDED
  t_rw_sss_split[int2(pixel_xy)] = float4(cascades, 0.f, cut, 1.f);
#endif
  return 1.f;
}

#ifdef BEND_SSS_EXTENDED
// Light Through Banners and Coloured Shadows (screen_space_shadows.hpp binds them while their rows are on): the banners'
// depth (their cloth G-buffer draws drawn again), the G-buffer's colour (those draws' target 1, linear as the sun draws read
// it), and the colour filter the sun draws read at t50 (rt_sun.hlsli RtSunColour). Unbound: no banners, no filter.
Texture2D<float> t_sss_thin : register(t5);
Texture2D<float4> t_sss_colour : register(t6);
RWTexture2D<unorm float4> t_rw_sss_tint : register(u2);

// Softer Away from the Caster (sss_distance / sss_distance_cascades: Bend's extended march with FindHit, swapped in by
// screen_space_shadows.hpp while its row is on), Attila's sss_bend WriteExtended: the sun's disk widens the shadow by the
// receiver's distance from its first shadowing sample x tan(half the disk), in render pixels at the receiver's distance,
// into the split texture's g as a share of SSS_MOST_PENUMBRA_2160 at this render height.
float3 SssViewPosition(float2 pixel, float depth, float2 render_size)
{
  const float2 uv = (floor(pixel) + 0.5f) / render_size;
  const float4 view = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f), inv_projection);
  return view.xyz / view.w;
}

void WriteExtended(DispatchParameters dp, int2 xy, float result, ExtendedResult extended)
{
  dp.OutputTexture[xy] = result;
  [branch] if (dp.FindThin)
  {
    // Attila's sss_bend: the banner's colour over its brightest channel (the light through it keeps its brightness).
    float3 filter = 0.f;
    if (extended.thin)
    {
      const float3 albedo = max(t_sss_colour.Load(int3(clamp(int2(extended.thin_xy), 0, int2(dp.RenderSize) - 1), 0)).rgb, 0.f);
      filter = (1.f - albedo / max(max(albedo.r, max(albedo.g, albedo.b)), 1.0004024e-3f)) * extended.thin_weight;
    }
    t_rw_sss_tint[xy] = float4(filter, 0.f);
  }
  uint2 split_size;
  t_rw_sss_split.GetDimensions(split_size.x, split_size.y);
  if (split_size.x == 0u) return;
  const float most = SSS_MOST_PENUMBRA_2160 * dp.RenderSize.y / 2160.f;
  float radius = 0.f;
  if (extended.hit && result < 1.f && SI.sss_distance_softness > 0.f)
  {
    const float3 receiver = SssViewPosition(float2(xy), extended.depth, dp.RenderSize);
    const float caster_depth = abs(t_sss_depth.Load(int3(clamp(int2(extended.hit_xy), 0, int2(dp.RenderSize) - 1), 0)));
    const float3 caster = SssViewPosition(extended.hit_xy, caster_depth, dp.RenderSize);
    radius = distance(receiver, caster) * tan(radians(SI.sss_distance_softness) * 0.5f) * 0.5f * dp.RenderSize.y * projection._m11
             / max(abs(receiver.z), 1e-3f);
  }
  t_rw_sss_split[xy] = float4(split_cascades, saturate(radius / max(most, 1.f)), split_cut, 1.f);
}
#endif
#endif

#ifdef SSS_PASSTHROUGH
// cs_passthrough: the game passed coords + 0.5 to ReadShadowMap, which adds 0.5 again: each pixel got the shadow of its
// diagonal neighbour, from that neighbour's depth at its corner (half a pixel off the position the depth belongs to).
// Half a display pixel at full size; at 33% 1.5: shadow acne on grazing rock, broken shadows while moving (ATN debug6,
// debug8; Bend's path was right). The pixel's own centre here.
[numthreads(32, 32, 1)]
void main(uint3 coords : SV_DispatchThreadID)
{
  t_rw_shadow[coords.xy] = ShadowCascades(coords.xy);
}
#else
[numthreads(WAVE_SIZE, 1, 1)]
void main(int3 group_id : SV_GroupID, int thread_id : SV_GroupThreadID)
{
  DispatchParameters dp;
  dp.SetDefaults();
  // Bend's parameters: the game's, or the add-on's rows (above 0).
  dp.SurfaceThickness = (SI.sss_thickness > 0.f) ? SI.sss_thickness : g_sss_surface_thickness;
  dp.BilinearThreshold = (SI.sss_edge_threshold > 0.f) ? SI.sss_edge_threshold : g_sss_bilinear_threshold;
  const float contrast = (SI.sss_contrast > 0.f) ? SI.sss_contrast : g_sss_shadow_contrast;
  dp.ShadowContrast = contrast;
  dp.UsePrecisionOffset = (SI.sss_precision_offset != 0.f);
#ifdef BEND_SSS_LIGHT_CASTERS
  // Light Through Foliage (foliage_light.hpp's versions of this pass): the depth's foliage pixels negative, this share
  // of the light through what they shadow.
  dp.CasterLight = SI.sss_foliage_light;
#endif
#ifdef BEND_SSS_EXTENDED
  dp.FindHit = true;
  // Light Through Banners where their depth is bound, Coloured Shadows where its filter is.
  uint2 thin_size;
  uint2 tint_size;
  t_sss_thin.GetDimensions(thin_size.x, thin_size.y);
  t_rw_sss_tint.GetDimensions(tint_size.x, tint_size.y);
  dp.ThinCasters = SI.sss_banner_light > 0.f && thin_size.x != 0u;
  dp.ThinLight = SI.sss_banner_light;
  dp.ThinDepth = t_sss_thin;
  dp.FindThin = dp.ThinCasters && tint_size.x != 0u;
#endif
  // Shadow stability (v27) [OURS: a player's choice, off by default]: the game's contrast 4 turns a depth difference into shadow within a quarter of
  // Bend's window, so shadows switch fully on / off between frames; halved (Bend's other recommended value, 2) they
  // fade in. Then Bend's IgnoreEdgePixels: depth edges (thin geometry, grazing surfaces) cast no shadow.
  if (SI.sss_stability >= 1.f) dp.ShadowContrast = max(contrast * 0.5f, 1.f);
  dp.IgnoreEdgePixels = (SI.sss_stability >= 2.f) || (SI.sss_ignore_edges != 0.f);
  // Attila's Bend rows (0: the game's): the hard and fade-out samples (multiples of 4, within the count below), the depth
  // read along the shadow's ray, the screen's edges mirrored.
  if (SI.sss_hard_samples > 0.f) dp.HardShadowSamples = int(SI.sss_hard_samples);
  if (SI.sss_fade_samples > 0.f) dp.FadeOutSamples = int(SI.sss_fade_samples);
  dp.BilinearSamplingOffsetMode = (SI.sss_along_ray != 0.f);
  dp.MirrorEdges = (SI.sss_mirror_edges != 0.f);
  dp.LightCoordinate = g_sss_light_coordinate;
  dp.WaveOffset = g_sss_wave_offset;
  dp.FarDepthValue = 1.0f;
  dp.NearDepthValue = 0.0f;
  dp.InvDepthTextureSize = g_render_target_dimensions.zw;
  dp.FullSize = screen_size.xy;
  dp.RenderSize = min(g_viewport_dimensions.xy, screen_size.xy);
  dp.DepthTexture = t_sss_depth;
  dp.OutputTexture = t_rw_shadow;
  dp.PointBorderSampler = s_sss_depth;

  WriteScreenSpaceShadow(dp, group_id, thread_id, 120 << clamp(int(SI.sss_samples), 0, 5));
}
#endif
