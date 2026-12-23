/*
 * SPDX-FileCopyrightText: Copyright (c) 2018-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

// Tests alone: NVIDIA's view normals from depth, its own text (nvpro-samples vk_animated_clusters, shaders/hbao_viewnormal.comp.glsl:35-104)
// in HLSL, served in place of twattila/depth_normal.hlsli, whose macros and entry it takes. Changed: GLSL's type names and comparisons; the
// 8-bit storage of the result left to the pass; `inverseDepth` in double, so that two sides that miss by the same are the same here too;
// and the three places marked WIRING, where the game's depth buffer and camera stand in for the sample's.

static const double kNoPlane = 1.0e30L;

// 1 / view depth, 0 for the background or outside the framebuffer
double inverseDepth(int2 fbPixel)
{
  if(any(fbPixel < (int2)0) || any(fbPixel >= DEPTH_NORMAL_SIZE))
    return 0.0L;
  // WIRING: hbaoViewDepth. The inverse projection's w of a depth buffer value is 1 / view depth (x the constant its z holds).
  const float depth = DEPTH_NORMAL_DEPTH(fbPixel);
  return (depth != DEPTH_NORMAL_SKY) ? ((double)depth * (double)inv_projection._m23 + (double)inv_projection._m33) : 0.0L;
}

float3 viewPos(int2 fbPixel, double invDepth)
{
  // WIRING: hbaoViewPos(hbaoFramebufferToClip(fbPixel), 1.0 / invDepth), by the pass's own camera and the pixel's depth.
  return DEPTH_NORMAL_POSITION(fbPixel, DEPTH_NORMAL_DEPTH(fbPixel));
}

// tangent along `step`, from the side that continues this pixel's plane, pointing along +step
float3 tangent(int2 f, double d0, float3 P, int2 step)
{
  double dPos1 = inverseDepth(f + step);
  double dPos2 = inverseDepth(f + step * 2);
  double dNeg1 = inverseDepth(f - step);
  double dNeg2 = inverseDepth(f - step * 2);

  double missPos = 2.0L * dPos1 - dPos2 - d0;
  double missNeg = 2.0L * dNeg1 - dNeg2 - d0;
  double errPos = (dPos1 > 0.0L && dPos2 > 0.0L) ? max(missPos, -missPos) : kNoPlane;
  double errNeg = (dNeg1 > 0.0L && dNeg2 > 0.0L) ? max(missNeg, -missNeg) : kNoPlane;

  // no side has two surface pixels: take whichever neighbour exists
  if(errPos >= kNoPlane && errNeg >= kNoPlane)
  {
    if(dPos1 > 0.0L)
      return viewPos(f + step, dPos1) - P;
    if(dNeg1 > 0.0L)
      return P - viewPos(f - step, dNeg1);
    return float3((float2)step, 0.0);
  }

  return errPos <= errNeg ? viewPos(f + step, dPos1) - P : P - viewPos(f - step, dNeg1);
}

// main(). WIRING: `f` is the full-size pixel the pass's own texel stands for.
float3 NvidiaPlaneNormal(int2 f, float depth, float3 position)
{
  double d0 = inverseDepth(f);
  if(d0 <= 0.0L)
    return float3(0.0, 0.0, -1.0);

  float3 P = viewPos(f, d0);
  float3 N = normalize(cross(tangent(f, d0, P, int2(1, 0)), tangent(f, d0, P, int2(0, 1))));
  if(dot(N, P) > 0.0)
    N = -N; // a visible surface faces against the ray from the eye

  return N;
}
