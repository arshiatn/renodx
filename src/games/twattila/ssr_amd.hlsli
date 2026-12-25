/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections in Attila (ssr_amd.hpp, R-2815 S2): FidelityFX SSSR and its reflections denoiser, SDK v1.1.4,
// whole (ffx_sssr\, ffx_dnsr\: MIT, Copyright (C) 2024 Advanced Micro Devices, Inc.; the denoiser's ClipAABB from Playdead's
// "Temporal Reprojection Anti-Aliasing", MIT, (c) 2015 Playdead). This file is what AMD's files ask of the program that runs
// them: their constants and the camera (the words: ffx_words.hlsli).
// The ray and tile lists are textures (every pixel's thread looks whether it has a ray), and the march's exit at few lanes is off
// by its own number, 0: Shader Model 5 has no wave intrinsics. The picture is the same.
// The camera is the game's (b0), its projection with DLSS's jitter in it, in metres from this frame's eye: AMD's thickness and
// depth weight count in metres, and the campaign map's units are none; places from the map's origin lose digits.
// The depth is turned round, 1 near and 0 far [AMD's sample: InvertedDepth]: the game's is a number near 1 a few hundred metres
// away, where 32 bits have no digits left for a ray's way in it.
#ifndef SRC_GAMES_TWATTILA_SSR_AMD_HLSLI_
#define SRC_GAMES_TWATTILA_SSR_AMD_HLSLI_

#include "./ffx_words.hlsli"

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4x4 view : packoffset(c1);
  float4x4 projection : packoffset(c5);
  float4x4 inv_view : packoffset(c13);
  float4x4 inv_projection : packoffset(c17);
}

// ssr_amd.hpp Settings.
cbuffer ssr_amd : register(b1)
{
  uint2 g_view_size;        // the scene's
  uint2 g_size;             // the reflections': its part of the pass's target
  float g_buffers_scale;    // the pass's
  float g_units_per_metre;
  float g_thickness;        // metres, where a ray begins (ssr_amd_intersect.cs)
  uint g_frame;
  uint g_steps;
  uint g_samples_per_quad;
  uint g_denoise;           // 0: one frame's rays alone
  uint g_has_motion;        // 0: the camera's motion
  uint g_from_eye;          // 1: the matrix below; 0: b4's
  uint3 g_padding;
  float4x4 g_previous_view_projection;  // the last frame's, for places from this frame's eye
}

// The last frame's camera_VS_PS (a copy).
cbuffer previous_camera : register(b4)
{
  float3 previous_camera_position : packoffset(c0);
  float4x4 previous_view : packoffset(c1);
  float4x4 previous_projection : packoffset(c5);
}

// AMD's defaults [FidelityFX SSSR 1.3 sample, UI.cpp Initialize; the SDK 1.1.4 sample has the same].
float RoughnessThreshold() { return 0.2f; }
float TemporalStabilityFactor() { return 0.7f; }
float VarianceThreshold() { return 0.f; }
bool TemporalVarianceGuidedTracingEnabled() { return g_denoise != 0u; }
uint MostDetailedMip() { return 0u; }
uint MinTraversalOccupancy() { return 0u; }  // AMD's 4: see above
uint MaxTraversalIntersections() { return g_steps; }
uint SamplesPerQuad() { return g_samples_per_quad; }
float DepthBufferThickness() { return g_thickness; }
uint FrameIndex() { return g_frame; }

uint2 RenderSize() { return g_size; }
float2 InverseRenderSize() { return 1.f / g_size; }

float4x4 Projection()
{
  float4x4 turned = projection;
  turned._m02_m12_m22_m32 = projection._m03_m13_m23_m33 - projection._m02_m12_m22_m32;
  return float4x4(turned[0] * g_units_per_metre, turned[1] * g_units_per_metre, turned[2] * g_units_per_metre, turned[3]);
}

// The distance from the projection above: the game's inverse has lost those digits.
float4x4 InvProjection()
{
  const float2 depth = projection._m23_m33 - projection._m22_m32;  // x + y / the distance
  return float4x4(inv_projection[0], inv_projection[1], float4(0.f, 0.f, 0.f, g_units_per_metre / depth.y),
                  float4(inv_projection[3].xyz, -depth.x / depth.y * g_units_per_metre));
}

float4x4 ViewMatrix() { return view; }  // AMD turns directions by it alone

float4x4 InvView() { return float4x4(inv_view[0], inv_view[1], inv_view[2], float4(0.f, 0.f, 0.f, 1.f)); }

float4x4 InvViewProjection() { return mul(InvProjection(), InvView()); }

float4x4 PrevViewProjection()
{
  float4x4 before = g_previous_view_projection;
  if (g_from_eye == 0u)
  {
    // From the two eyes' difference: the whole matrix loses the digits of a place far from the map's origin.
    before = previous_view;
    before[3] = float4(mul(camera_position - previous_camera_position, (float3x3)previous_view), 1.f);
    before = mul(before, previous_projection);
  }
  return float4x4(before[0] * g_units_per_metre, before[1] * g_units_per_metre, before[2] * g_units_per_metre, before[3]);
}

#endif  // SRC_GAMES_TWATTILA_SSR_AMD_HLSLI_
