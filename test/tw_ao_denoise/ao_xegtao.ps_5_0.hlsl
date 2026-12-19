// NR11's arm X: Intel's denoiser without TAA in the place of ours (ao_denoise.ps_5_0.hlsl): XeGTAO_Denoise, one pass, its
// final one, beta 1.2 (Intel, MIT: xegtao\). Test builds only. Its functions are theirs (xegtao_denoise.hlsli); the body is
// XeGTAO_Denoise's (XeGTAO.hlsli:734-826) for one pixel, read with Load in place of its gathers, since theirs writes two
// pixels of an 8-bit UAV at once. Left out: its x 1.5 at the end (:719, which undoes the main pass's division by it, :200;
// our raw AO has none) and the 8 bits of the AO.
// [OURS: the edges are taken at the pixels the AO texels stand for (AoPointOf), so that X and N filter one raw AO. Below Full
// that grid is not even and Intel's slope test expects an even one: at 3/4 bare flat ground keeps 0.90 of the filter at
// 20-50 m, 0.60 at 50-100 m and 0.46 at 100-150 m under a camera 3 m up, 0.88 or more from 10 m up.]
// AO_ARM_OPEN_EDGES: the test's control, a 3 x 3 that closes at no edge.
#define AO_BITMASK
#define AO_DENOISE
#define main AoDenoiseMain
#include "../../src/games/twattila/shaders/ssao00_0xBD389EF1.ps_5_0.hlsl"
#undef main

#include "./xegtao/xegtao_denoise.hlsli"

static const float DENOISE_BLUR_BETA = 1.2f;  // XeGTAO.h:189

int2 InView(int2 texel)
{
  return clamp(texel, 0, int2(ao_view_texels) - 1);
}

// The depth of the AO texel's pixel in view space, as their prefiltered depth's (XeGTAO_MainPass reads it, :240-263).
float ViewDepth(int2 texel)
{
  const float2 uv = g_screen_size.zw * (AoPointOf(uint2(InView(texel))) + g_vpos_texel_offset);
  return AoViewPosition(uv, AoTanHalfFov()).z;
}

// XeGTAO_MainPass:262-263, packed and unpacked as their edges texture does (R8_UNORM).
float4 Edges(int2 texel)
{
#if AO_ARM_OPEN_EDGES
  return 1.f;
#endif
  texel = InView(texel);
  const float packed = XeGTAO_PackEdges(XeGTAO_CalculateEdges(ViewDepth(texel), ViewDepth(texel - int2(1, 0)), ViewDepth(texel + int2(1, 0)),
                                                              ViewDepth(texel - int2(0, 1)), ViewDepth(texel + int2(0, 1))));
  return XeGTAO_UnpackEdges(round(packed * 255.f) / 255.f);
}

float Visibility(int2 texel)
{
  return AO_LOAD(InView(texel)).x;
}

void main(float4 v0 : SV_Position0, float2 v1 : TEXCOORD0, float2 w1 : TEXCOORD1, out float4 o0 : SV_Target0)
{
  const int2 texel = int2(v0.xy);
  const float2 center = AO_LOAD(texel);
  // The sky: their main pass writes 1 there and its edges close it; ours marks it with distance 0.
  if (!(center.y > 0.f)) {
    o0 = float4(center, 0.f, 0.f);
    return;
  }
  const float diagonal_weight = 0.85f * 0.5f;
  const float4 edges_l = Edges(texel - int2(1, 0));
  const float4 edges_t = Edges(texel - int2(0, 1));
  const float4 edges_r = Edges(texel + int2(1, 0));
  const float4 edges_b = Edges(texel + int2(0, 1));
  float4 edges_c = Edges(texel);
  edges_c *= float4(edges_l.y, edges_r.x, edges_t.w, edges_b.z);
  const float leak_threshold = 2.5f;
  const float leak_strength = 0.5f;
  const float edginess = (saturate(4.f - leak_threshold - dot(edges_c, 1.f)) / (4.f - leak_threshold)) * leak_strength;
  edges_c = saturate(edges_c + edginess);

  const float weight_tl = diagonal_weight * (edges_c.x * edges_l.z + edges_c.z * edges_t.x);
  const float weight_tr = diagonal_weight * (edges_c.z * edges_t.y + edges_c.y * edges_r.z);
  const float weight_bl = diagonal_weight * (edges_c.w * edges_b.x + edges_c.x * edges_l.w);
  const float weight_br = diagonal_weight * (edges_c.y * edges_r.w + edges_c.w * edges_b.y);

  float weights = DENOISE_BLUR_BETA;
  float sum = center.x * weights;
  XeGTAO_AddSample(Visibility(texel + int2(-1, 0)), edges_c.x, sum, weights);
  XeGTAO_AddSample(Visibility(texel + int2(1, 0)), edges_c.y, sum, weights);
  XeGTAO_AddSample(Visibility(texel + int2(0, -1)), edges_c.z, sum, weights);
  XeGTAO_AddSample(Visibility(texel + int2(0, 1)), edges_c.w, sum, weights);
  XeGTAO_AddSample(Visibility(texel + int2(-1, -1)), weight_tl, sum, weights);
  XeGTAO_AddSample(Visibility(texel + int2(1, -1)), weight_tr, sum, weights);
  XeGTAO_AddSample(Visibility(texel + int2(-1, 1)), weight_bl, sum, weights);
  XeGTAO_AddSample(Visibility(texel + int2(1, 1)), weight_br, sum, weights);
  o0 = float4(sum / weights, center.y, 0.f, 0.f);
}
