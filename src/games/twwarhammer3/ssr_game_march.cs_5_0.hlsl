// fx_environment_specular_light cs50_raycast (EF6B7767): the game's, swapped in only for its rows (addon.cpp reflections).
cbuffer camera : register(b0)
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
  float real_time_in_sec : packoffset(c35.z);
  float update_time_in_sec : packoffset(c35.w);
  float2 g_inverse_focal_length : packoffset(c36);
  float g_vertical_fov : packoffset(c36.z);
  float g_aspect_ratio : packoffset(c36.w);
  float4 g_screen_size : packoffset(c37);
  float g_vpos_texel_offset : packoffset(c38);
  float4 g_viewport_dimensions : packoffset(c39);
  float2 g_viewport_origin : packoffset(c40);
  float4 g_render_target_dimensions : packoffset(c41);
  float4 g_camera_temp0 : packoffset(c42);
  float4 g_camera_temp1 : packoffset(c43);
  float4 g_camera_temp2 : packoffset(c44);
  float4 g_clip_rect : packoffset(c45);
  float3 g_vr_head_rotation : packoffset(c46);
  int g_num_of_samples : packoffset(c46.w);
  float g_supersampling : packoffset(c47);
  float4 g_mouse_position : packoffset(c48);
  float3 g_frustum_points[8] : packoffset(c49);
  float4 g_frustum_planes[6] : packoffset(c57);
  float g_orthographic : packoffset(c63);
  float g_overlay_lerp : packoffset(c63.y);
  float g_overlay_parchment_lerp : packoffset(c63.z);
  float g_overlay_show_details : packoffset(c63.w);
  float g_amount_shadow_in_far_distance : packoffset(c64);
  float2 g_camera_jitter : packoffset(c64.y);
  float2 g_prev_camera_jitter : packoffset(c65);
  uint g_debug_visualization_flags : packoffset(c65.z);
  bool g_taa_is_enabled : packoffset(c65.w);
}

Texture2D<float4> gbuffer_channel_1_texture : register(t0);
Texture2D<float4> gbuffer_channel_2_texture : register(t1);
Texture2D<float4> gbuffer_channel_3_texture : register(t2);
Texture2D<float4> gbuffer_channel_4_texture : register(t3);
Texture2D<float4> t_hierarchical_depth : register(t4);
RWTexture2D<float2> t_rw_hit : register(u0);


// 3Dmigoto declarations
#define cmp -

// addon.cpp reflections: z 1 also where the G-buffer flags' bit 0 is set (WH2's gate, 143BD25C; this one was closed to water),
// w 1 one march pixel to a render pixel (render at most half the display: the targets hold it); ssr_march_steps the march's
// step cap (Reflection Quality x 100; 0 the game's 100). Unbound: the game's.
cbuffer ssr_march_flags : register(b1) {
  uint4 ssr_march_flags;
  uint ssr_march_steps;
};


[numthreads(16, 16, 1)]
void main(uint3 vThreadID : SV_DispatchThreadID)
{
  float4 r0,r1,r2,r3,r4,r5,r6,r7,r8,r9,r10,r11,r12,r13,r14;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xy = (int2)vThreadID.xy;
  r1.xy = float2(0.5,0.5) + r0.xy;
  const bool ssr_all_surfaces = ssr_march_flags.z != 0u;
  const bool ssr_one_to_one = ssr_march_flags.w != 0u;
  const float ssr_scale = ssr_one_to_one ? 1.f : 0.5f;
  r1.zw = ssr_scale * g_viewport_dimensions.xy;
  r2.xy = (uint2)vThreadID.xy << int2(1,1);
  gbuffer_channel_4_texture.GetDimensions(0, uiDest.x, uiDest.y, uiDest.z);
  r2.zw = uiDest.xy;
  r3.xy = (uint2)r2.zw;
  r2.zw = (int2)r2.zw + int2(-1,-1);
  r4.zw = float2(0,0);
  r5.zw = float2(1,-1);
  r6.xyz = float3(0,0,0);
  r7.xyz = float3(0,0,0);
  r0.w = 0;
  r3.zw = float2(0,0);
  r8.x = 0;
  while (true) {
    r6.w = cmp((int)r8.x >= 2);
    if (r6.w != 0) break;
    r9.xyz = r6.xyz;
    r10.xyz = r7.xyz;
    r6.w = r0.w;
    r7.w = r3.z;
    r8.z = r3.w;
    r8.y = 0;
    while (true) {
      r8.w = cmp((int)r8.y >= 2);
      if (r8.w != 0) break;
      r11.xy = (int2)r2.xy + (int2)r8.xy;
      r11.xy = ssr_one_to_one ? float2(vThreadID.xy) + 0.5f : (float2)(int2)r11.xy;
      r11.xy = g_screen_size.zw * r11.xy;
      r11.xy = r11.xy * r3.xy;
      r11.xy = floor(r11.xy);
      r11.xy = (int2)r11.xy;
      r11.xy = max(int2(0,0), (int2)r11.xy);
      r4.xy = min((int2)r11.xy, (int2)r2.zw);
      r11.xy = gbuffer_channel_1_texture.Load(r4.xyw).xy;
      r12.xyz = gbuffer_channel_2_texture.Load(r4.xyw).xyz;
      r13.xyz = gbuffer_channel_3_texture.Load(r4.xyz).xyw;
      r5.xy = r11.xy * float2(2,2) + float2(-1,-1);
      r11.z = dot(r5.xyz, -r5.xyw);
      r4.x = max(0, r11.z);
      r4.x = sqrt(r4.x);
      r11.xy = r5.xy * r4.xx;
      r11.xyz = r11.xyz * float3(2,2,-2) + float3(0,0,1);
      r14.x = dot(r11.xyz, inv_view._m00_m10_m20);
      r14.y = dot(r11.xyz, inv_view._m01_m11_m21);
      r14.z = dot(r11.xyz, inv_view._m02_m12_m22);
      r4.x = 255 * r13.z;
      r4.x = round(r4.x);
      r7.w = (uint)r4.x;
      r11.xyz = float3(-0.0399999991,-0.0399999991,-0.0399999991) + r12.xyz;
      r11.xyz = r13.xxx * r11.xyz + float3(0.0399999991,0.0399999991,0.0399999991);
      r4.x = saturate(1 + -r13.y);
      r4.y = (int)r7.w & 96;
      r4.y = cmp((int)r4.y == 64);
      r4.y = r4.y ? 11 : 1;
      r6.w = r4.x * r4.y + r6.w;
      r9.xyz = r14.xyz * r4.yyy + r9.xyz;
      r10.xyz = r11.xyz * r4.yyy + r10.xyz;
      r8.z = r8.z + r4.y;
      r8.y = (int)r8.y + 1;
    }
    r6.xyz = r9.xyz;
    r7.xyz = r10.xyz;
    r0.w = r6.w;
    r3.z = r7.w;
    r3.w = r8.z;
    r8.x = (int)r8.x + 1;
  }
  r2.xyz = r6.xyz / r3.www;
  r2.w = dot(r2.xyz, r2.xyz);
  r2.w = rsqrt(r2.w);
  r2.xyz = r2.xyz * r2.www;
  r4.xyz = r7.xyz / r3.www;
  r0.w = r0.w / r3.w;
  r5.xy = (int2)r1.xy;
  r5.zw = float2(0,0);
  r2.w = t_hierarchical_depth.Load(r5.xyz).x;
  r5.z = -9.99999975e-005 + r2.w;
  r3.xy = g_viewport_dimensions.zw * r1.xy;
  r5.xy = r3.xy * (float2(2,-2) / ssr_scale) + float2(-1,1);
  r5.w = 1;
  r6.x = dot(r5.xyzw, inv_view_projection._m00_m10_m20_m30);
  r6.y = dot(r5.xyzw, inv_view_projection._m01_m11_m21_m31);
  r6.z = dot(r5.xyzw, inv_view_projection._m02_m12_m22_m32);
  r2.w = dot(r5.xyzw, inv_view_projection._m03_m13_m23_m33);
  r6.xyz = r6.xyz / r2.www;
  r6.w = 1;
  r7.x = dot(r6.xyzw, view._m00_m10_m20_m30);
  r7.y = dot(r6.xyzw, view._m01_m11_m21_m31);
  r7.z = dot(r6.xyzw, view._m02_m12_m22_m32);
  r3.xyw = -camera_position.xyz + r6.xyz;
  r2.w = dot(r3.xyw, r3.xyw);
  r2.w = rsqrt(r2.w);
  r5.xyw = r3.xyw * r2.www;
  r4.w = dot(r5.xyw, r2.xyz);
  r6.x = r4.w + r4.w;
  r6.xyz = r2.xyz * -r6.xxx + r5.xyw;
  r8.x = dot(r6.xyz, view._m00_m10_m20);
  r8.y = dot(r6.xyz, view._m01_m11_m21);
  r8.z = dot(r6.xyz, view._m02_m12_m22);
  r6.w = cmp(0 < r8.z);
  r9.xy = camera_near_far.yx + -r7.zz;
  r9.xy = r9.xy / r8.zz;
  r6.w = r6.w ? r9.x : r9.y;
  r7.xyz = r8.xyz * r6.www + r7.xyz;
  r7.w = 1;
  r8.x = dot(r7.xyzw, projection._m00_m10_m20_m30);
  r8.y = dot(r7.xyzw, projection._m01_m11_m21_m31);
  r8.z = dot(r7.xyzw, projection._m02_m12_m22_m32);
  r6.w = dot(r7.xyzw, projection._m03_m13_m23_m33);
  r7.xyz = r8.xyz / r6.www;
  r7.xyz = r7.xyz * float3(0.5,-0.5,1) + float3(0.5,0.5,0);
  r8.yz = r7.xy * r1.zw;
  r0.w = 1 + -r0.w;
  r6.w = saturate(dot(r2.xyz, -r6.xyz));
  r4.w = saturate(r4.w);
  r7.w = r0.w * r0.w;
  r8.x = 0.5 * r7.w;
  r7.w = -r7.w * 0.5 + 1;
  r6.w = r6.w * r7.w + r8.x;
  r6.w = 1 / r6.w;
  r4.w = r4.w * r7.w + r8.x;
  r4.w = 1 / r4.w;
  r4.w = r6.w * r4.w;
  r4.w = saturate(0.25 * r4.w);
  r0.w = 1.57079637 * r0.w;
  r0.w = sin(-r0.w);
  r0.w = 1 + r0.w;
  r3.xyw = -r3.xyw * r2.www + -r6.xyz;
  r2.w = dot(r3.xyw, r3.xyw);
  r2.w = rsqrt(r2.w);
  r3.xyw = r3.xyw * r2.www;
  r2.w = saturate(dot(-r5.xyw, r3.xyw));
  r3.x = r2.w * -5.55472994 + -6.98316002;
  r2.w = r3.x * r2.w;
  r2.w = exp2(r2.w);
  r3.xyw = float3(1,1,1) + -r4.xyz;
  r3.xyw = r3.xyw * r2.www;
  r3.xyw = r0.www * r3.xyw + r4.xyz;
  r3.xyw = r4.www * r3.xyw;
  r0.w = (int)r3.z & 96;
  r0.w = cmp((int)r0.w == 64 || (ssr_all_surfaces && ((int)r3.z & 1) != 0));
  r2.w = dot(r3.xyw, r3.xyw);
  r2.w = cmp(0.00200000009 < r2.w);
  r0.w = r0.w ? r2.w : 0;
  r1.zw = -r7.xy * r1.zw + r0.xy;
  r1.z = dot(r1.zw, r1.zw);
  r1.z = cmp(r1.z >= 9.99999975e-005);
  r0.w = r0.w ? r1.z : 0;
  r1.z = dot(r2.xyz, -r5.xyw);
  r1.z = cmp(0 < r1.z);
  r0.w = r0.w ? r1.z : 0;
  if (r0.w != 0) {
    r1.zw = g_screen_size.zw * r1.xy * (ssr_one_to_one ? 0.5f : 1.f);
    r2.xy = (ssr_one_to_one ? 1.f : 0.5f) * g_screen_size.xy;
    r0.z = r5.z;
    r8.w = r7.z;
    // The game rounds the end point's mul (before the if) and this subtraction (inside) apart; fxc moves our mul
    // into the if, where the driver would fuse the two. ssr_scale * (ssr_one_to_one ? 1 : 2) is 1 in both modes and
    // comes from the march-flags cbuffer: the driver can't fold it (it doesn't know the cbuffer value), so the mad
    // keeps the two roundings. A compiler could fold the two flag selects; fxc doesn't (R-618).
    r3.yzw = r8.yzw * (ssr_scale * (ssr_one_to_one ? 1.f : 2.f)) + -r0.xyz;
    r0.w = saturate(-inv_view._m21);
    // One literal factor (no ssr_scale * width mul), as the game's width * 0.25: pays for the separate mul below
    // (R-618).
    const float ssr_half_width = (ssr_one_to_one ? 0.5f : 0.25f) * g_viewport_dimensions.x;
    r2.z = ssr_half_width;
    r0.w = 1 + -r0.w;
    r2.w = r2.z * r0.w;
    r4.x = -ssr_half_width + r1.x;
    // abs (r2.w >= +0, same bits) keeps fxc from fusing the mul above into this subtraction: rounded on its own, as
    // the game's mul + mad (R-618).
    r2.w = ssr_half_width + -abs(r2.w);
    r0.w = -r2.z * r0.w + abs(r4.x);
    r2.z = 1 / r2.w;
    r0.w = saturate(r2.z * r0.w);
    r2.z = r0.w * -2 + 3;
    r0.w = r0.w * r0.w;
    r0.w = r2.z * r0.w;
    r2.z = cmp(0 < r4.x);
    r2.w = cmp(r4.x < 0);
    r2.z = (int)-r2.z + (int)r2.w;
    r2.w = cmp(0 < r3.y);
    r4.x = cmp(r3.y < 0);
    r2.w = (int)-r2.w + (int)r4.x;
    r2.z = cmp((int)r2.w == (int)r2.z);
    r2.z = r2.z ? 1.000000 : 0;
    r0.w = r2.z * -r0.w + 1;
    r3.x = r3.y * r0.w;
    r2.zw = (int2)g_screen_size.xy;
    r2.zw = (uint2)r2.zw >> int2(1,1);
    r2.zw = ssr_one_to_one ? floor(g_viewport_dimensions.xy) : (float2)(int2)r2.zw;
    r4.xy = cmp(r3.xz >= float2(0,0));
    r4.xy = r4.xy ? float2(1,1) : 0;
    r4.zw = cmp(r3.xz < float2(0,0));
    r4.zw = r4.zw ? float2(-1,-1) : float2(-0,-0);
    r1.xy = r4.zw + r1.xy;
    r1.xy = r1.xy + r4.xy;
    r1.xy = r1.xy + -r0.xy;
    r1.xy = r1.xy / r3.xz;
    r0.w = min(r1.x, r1.y);
    r0.xyz = r3.xzw * r0.www + r0.xyz;
    r5.xy = r0.xy;
    r6.x = r0.z;
    r0.w = 0;
    r1.xy = float2(0,0);
    while (true) {
      r3.y = cmp(r0.w < 0);
      r1.y = 0;
      if (r3.y != 0) break;
      r3.y = 1 + r1.x;
      r5.w = cmp((ssr_march_steps != 0u ? (float)ssr_march_steps : 100.f) < r1.x);
      r7.xy = cmp(r5.xy < float2(0,0));
      r6.w = (int)r7.y | (int)r7.x;
      r5.w = (int)r5.w | (int)r6.w;
      r7.xy = cmp(r5.xy >= r2.zw);
      r6.w = (int)r7.y | (int)r7.x;
      r5.w = (int)r5.w | (int)r6.w;
      r6.w = cmp(0 >= r6.x);
      r5.w = (int)r5.w | (int)r6.w;
      r6.w = cmp(r6.x >= 0.999899983);
      r5.w = (int)r5.w | (int)r6.w;
      if (r5.w != 0) {
        r1.y = -1;
        break;
      }
      r6.w = (int)r0.w;
      r6.w = 1 << (int)r6.w;
      r6.w = (int)r6.w;
      r7.xy = r5.xy / r6.ww;
      r7.xy = floor(r7.xy);
      r7.zw = float2(0.5,0.5) + r7.xy;
      r8.xy = (int2)r7.zw;
      r8.zw = (int2)r0.ww;
      r8.xy = t_hierarchical_depth.Load(r8.xyz).xy;
      r8.z = cmp(r0.w == 0.000000);
      r8.w = 0.00700000022 + r8.x;
      r8.w = min(r8.y, r8.w);
      r8.y = r8.z ? r8.w : r8.y;
      r8.xy = r8.xy + -r6.xx;
      r8.xy = r8.xy / r3.ww;
      r8.z = min(r8.x, r8.y);
      r8.z = max(0, r8.z);
      r5.z = r6.x;
      r6.xyz = r3.wxz * r8.zzz + r5.zxy;
      r8.zw = r6.yz / r6.ww;
      r8.zw = floor(r8.zw);
      r8.zw = float2(0.5,0.5) + r8.zw;
      r8.xy = cmp(r8.xy < float2(0,0));
      r8.x = r8.y ? r8.x : 0;
      r7.zw = floor(r7.zw);
      r8.yz = floor(r8.zw);
      r7.zw = cmp(r7.zw != r8.yz);
      r7.z = (int)r7.w | (int)r7.z;
      r7.z = (int)r7.z | (int)r8.x;
      if (r7.z != 0) {
        r7.xy = r7.xy * r6.ww + r4.zw;
        r7.xy = float2(0.5,0.5) + r7.xy;
        r7.xy = r4.xy * r6.ww + r7.xy;
        r7.xy = r7.xy + -r5.xy;
        r7.xy = r7.xy / r3.xz;
        r6.w = min(r7.x, r7.y);
        r6.xyz = r3.wxz * r6.www + r5.zxy;
        r6.w = 2 + r0.w;
        r0.w = min(7, r6.w);
        r5.xy = r6.yz;
      } else {
        r5.xy = r6.yz;
      }
      r0.w = -1 + r0.w;
      r1.x = r3.y;
      r1.y = r5.w;
    }
    r0.xy = cmp(r5.xy < float2(0,0));
    r0.x = (int)r0.y | (int)r0.x;
    r0.yz = cmp(r5.xy >= r2.zw);
    r0.y = (int)r0.z | (int)r0.y;
    r0.x = (int)r0.y | (int)r0.x;
    r0.y = cmp(0 >= r6.x);
    r0.x = (int)r0.y | (int)r0.x;
    r0.y = cmp(r6.x >= 0.999899983);
    r0.x = (int)r0.y | (int)r0.x;
    r0.x = (int)r1.y | (int)r0.x;
    r5.z = 1;
    r0.xzw = r0.xxx ? float3(0,0,0) : r5.zxy;
    r0.zw = r0.zw / r2.xy;
    r0.zw = -r1.zw * float2(2,2) + r0.zw;
    r0.z = dot(r0.zw, r0.zw);
    r0.z = sqrt(r0.z);
    r0.z = exp2(-r0.z);
    r0.y = 65504 * r0.z;
  } else {
    r0.xy = float2(0,9.99999975e-006);
  }
  t_rw_hit[vThreadID.xy] = r0.xy;
  return;
}