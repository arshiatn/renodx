// The Dawnless Days' own build of trees00 (rigidtreebillboard.hlsl vs30_shadow, sm_3_0): far trees' cards in the sun's shadow maps, each
// leaned by its place the more the light looks down.

#define cmp
#define asfloatbits(value) asfloat((asuint(value) * 3u) * 0xaaaaaaabu)

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4x4 view : packoffset(c1);
  float4x4 projection : packoffset(c5);
  float4x4 view_projection : packoffset(c9);
  float4x4 inv_view : packoffset(c13);
  float4x4 inv_projection : packoffset(c17);
  float4x4 inv_view_projection : packoffset(c21);
  float4 camera_near_far : packoffset(c25);
  float time_in_sec : packoffset(c26);
  float2 g_inverse_focal_length : packoffset(c26.y);
  float g_vertical_fov : packoffset(c26.w);
  float4 g_screen_size : packoffset(c27);
  float g_vpos_texel_offset : packoffset(c28);
  float4 g_viewport_dimensions : packoffset(c29);
  float4 g_render_target_dimensions : packoffset(c30);
  float4 g_camera_temp0 : packoffset(c31);
  float4 g_camera_temp1 : packoffset(c32);
  float4 g_camera_temp2 : packoffset(c33);
  float4 g_clip_rect : packoffset(c34);
  int g_num_of_samples : packoffset(c35);
}

void main(
  float4 v0 : POSITION0,
  float2 v1 : TEXCOORD0,
  float4 v2 : TEXCOORD1,
  float4 v3 : TEXCOORD2,
  float v4 : TEXCOORD3,
  out float4 o0 : SV_Position0,
  out float4 o1 : TEXCOORD0,
  out float4 o2 : TEXCOORD1,
  out float3 out_o3_xyz : TEXCOORD2,
  out float out_o3_w : TEXCOORD3)
{
  float4 o3 = 0;
  float4 r0,r1,r2,r3,r4,r5,r6,r7;

  r0.x = saturate(-inv_view._m21);
  r0.y = r0.x * r0.x;
  r0.x = r0.x * r0.y;
  r0.yz = float2(0.820224702,0.880596995) * v2.xz;
  r0.yz = frac(r0.yz);
  r0.yw = r0.yz * float2(2.0,2.0) + float2(-1.0,-1.0);
  r1.z = 0.0;
  // RenoDX: towards the light, one way for all cards, as in trees00_0xF5545825: this build turns them to the light camera's place too.
  r3.xy = -view._m02_m22;
  r2.w = dot(r3.xy, r3.xy);
  r1.x = rsqrt(r2.w);
  r1.yw = r1.xx * r3.xy;
  r2.xyz = float3(r1.w, 0.0, -r1.y);
  r2.w = dot(r2.xz, r2.xz);
  r2.w = rsqrt(r2.w);
  r4.xyz = r2.www * r2.xyz;
  r5.xyz = r1.wyz * r4.yzx;
  r5.xyz = r1.zwy * r4.zxy + -r5.xyz;
  r0.z = 0.5;
  r1.z = dot(r0.yzw, r0.yzw);
  r6.x = rsqrt(r1.z);
  r7.xyz = r0.yzw * r6.xxx + -r5.xyz;
  r6.yzw = r0.yzw * r6.xxx;
  r0.yzw = r0.xxx * r7.xyz + r5.xyz;
  r0.yzw = v0.yyy * r0.yzw;
  r5.xyz = float3(-r6.w, 0.0, r6.y);
  r2.xyz = -r2.xyz * r2.www + r5.xyz;
  r2.xyz = r0.xxx * r2.xyz + r4.xyz;
  r0.yzw = v0.xxx * r2.xyz + r0.yzw;
  r2.xyz = r0.yzw * v3.www + v2.xyz;
  r2.w = 1.0;
  o0.x = dot(r2.xyzw, view_projection._m00_m10_m20_m30);
  o0.y = dot(r2.xyzw, view_projection._m01_m11_m21_m31);
  o0.z = dot(r2.xyzw, view_projection._m02_m12_m22_m32);
  o0.w = dot(r2.xyzw, view_projection._m03_m13_m23_m33);
  o2.xyz = r2.xyz;
  // The card's normal: r1.yw is the way to the light on the ground, leaned as the card is.
  r7.x = r6.z * r5.z;
  r7.y = r6.y * r5.y;
  r7.x = r5.y * r6.w + -r7.x;
  r7.y = r5.x * r6.z + -r7.y;
  r7.xy = -r3.xy * r1.xx + r7.xy;
  o3.yz = r0.xx * r7.xy + r1.yw;
  // Which of the four pictures of the tree: as the game's own, from here on.
  r0.x = dot(v3.xz, v3.xz);
  r0.x = rsqrt(r0.x);
  r0.xy = v3.xz * r0.xx;
  r0.z = r0.y * r1.y;
  r0.z = r0.x * r1.w + -r0.z;
  r0.x = dot(r0.xy, r1.yw);
  r0.y = asfloat(cmp(r0.z < 0.0) ? ~0u : 0u);
  r0.z = abs(r0.x) * -0.0187292993 + 0.0742610022;
  r0.z = r0.z * abs(r0.x) + -0.212114394;
  r0.z = r0.z * abs(r0.x) + 1.57072878;
  // RenoDX: rounding can take the game's own below 0 for a card that stands in the light's line; its root was then no number.
  r0.w = max(0.0, 1.0 + -abs(r0.x));
  r0.x = asfloat(cmp(r0.x < -r0.x) ? ~0u : 0u);
  r0.w = sqrt(r0.w);
  r1.x = r0.z * r0.w;
  r1.x = r1.x * -2.0 + 3.14159274;
  r0.x = asfloatbits(asint(r0.x) & asint(r1.x));
  r0.x = r0.z * r0.w + r0.x;
  r0.z = 6.28318548 + -r0.x;
  r0.x = asfloatbits(asuint(r0.y) ? asuint(r0.x) : asuint(r0.z));
  r0.x = 0.159154937 * r0.x;
  r0.x = frac(r0.x);
  r0.x = 4.0 * r0.x;
  o1.z = floor(r0.x);
  o1.w = frac(r0.x);
  o1.xy = v1.xy;
  o2.w = v3.w;
  o3.x = 1.0 + -v2.w;
  o3.w = v4.x;
  out_o3_xyz = o3.xyz;
  out_o3_w = o3.w;
}
