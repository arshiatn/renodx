// ---- Created with 3Dmigoto v1.3.16 on Thu Sep 24 04:50:57 2026

// ROME REMASTERED cutscene00 - video (the main menu's moving background too), limited-range YUV -> RGB x vertex colour.
// The game decodes every video as BT.601; Correct Video Colors: the BT.709 videos as BT.709.
// Stock has no clamp; the YUV maths overshoots below 0 and above 1, which the UNORM
// target used to hide. Video is mastered for a 2.2 screen; scene paper white.

Texture2D<float4> t2 : register(t2);

Texture2D<float4> t1 : register(t1);

Texture2D<float4> t0 : register(t0);

SamplerState s5_s : register(s5);


// 3Dmigoto declarations
#define cmp -
#include "../autohdr.hlsli"


void main(
  float4 v0 : SV_POSITION0,
  float4 v1 : COLOR0,
  float2 v2 : TEXCOORD0,
  out float4 o0 : SV_TARGET0)
{
  float4 r0,r1;
  uint4 bitmask, uiDest;
  float4 fDest;

  // Unmarked videos are BT.709 when HD, as mpv's mp_csp_guess_colorspace and libplacebo's pl_color_system_guess_ycbcr
  // decide it; the 121 marked ones carry the same answer. The game makes this plane exactly as large as the video.
  // Barbarian Invasion's intro (3840x1620), unmarked, is BT.601 all the same: SEGA's blue and the gold logo (OP-321).
  uint2 video_size;
  t0.GetDimensions(video_size.x, video_size.y);
  const bool is_bt709 = (video_size.x >= 1280u || video_size.y > 576u) && !(video_size.x == 3840u && video_size.y == 1620u);
  // V to red, V to green, U to green, U to blue.
  const float4 chroma = ((SI.video_bt709 != 0.f && is_bt709)
                             ? float4(1.79274107f, 0.532909329f, 0.213248614f, 2.11240179f)
                             : float4(1.59602678f, 0.812967658f, 0.391762286f, 2.01723218f));

  r0.x = t2.Sample(s5_s, v2.xy).w;
  r0.x = -0.501960814 + r0.x;
  r0.xy = chroma.xy * r0.xx;
  r0.z = t1.Sample(s5_s, v2.xy).w;
  r0.z = -0.501960814 + r0.z;
  r0.y = r0.z * chroma.z + r0.y;
  r0.z = chroma.w * r0.z;
  r0.w = t0.Sample(s5_s, v2.xy).w;
  r0.w = -0.0627451017 + r0.w;
  r1.y = r0.w * 1.16438353 + -r0.y;
  r1.x = r0.w * 1.16438353 + r0.x;
  r1.z = r0.w * 1.16438353 + r0.z;
  o0.xyz = v1.xyz * r1.xyz;
  o0.w = v1.w;

  // Restore the UNORM clamp lost to the FP16 upgrade.
  o0 = saturate(o0);

  // Video AutoHDR stretches 8-bit steps: Video Dithering adds 1 code value (peak to peak) of interleaved gradient
  // noise first, static in screen space.
  if (HDR >= 1.f && SI.video_autohdr > 0.f && SI.video_dithering != 0.f) {
    o0.xyz += (frac(52.9829189f * frac(dot(floor(v0.xy), float2(0.06711056f, 0.00583715f)))) - 0.5f) / 255.f;
  }
  o0.xyz = EncodeFrame(
      AutoHdrHighlights(DecodeFrame(saturate(o0.xyz)), SI.video_autohdr)
      * (SI.diffuse_white_nits / SI.graphics_white_nits));
  return;
}
