/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_AA_HLSLI_
#define SRC_GAMES_TWATTILA_AA_HLSLI_

// Anti-aliasing (anti_aliasing.hpp): the settings of its compute shaders. The upscalers run on the lit scene before the
// tone mapper (linear BT.709, nothing below 0) where the game has that path, as NVIDIA asks (DLSS Programming Guide
// 310.9.16 3.1: "before tone mapping", as close to the start of post processing as possible); SMAA, CMAA2 and TAA, and
// the upscalers elsewhere, on the tone mapper's output (signed BT.709: wide colours below 0; Attila's t00 writes it
// linear in the HDR modes, rrbi_ G0).
cbuffer aa_settings : register(b0)
{
  float4 g_aa_metrics;              // 1 / width, 1 / height, width, height (SMAA_RT_METRICS)
  float g_smaa_threshold;           // SMAA's SMAA_THRESHOLD
  float g_smaa_search_steps;        // SMAA_MAX_SEARCH_STEPS
  float g_smaa_search_steps_diag;   // SMAA_MAX_SEARCH_STEPS_DIAG
  float g_smaa_corner_rounding;     // SMAA_CORNER_ROUNDING
  float g_cmaa2_edge_threshold;     // CMAA2's edge threshold (its quality preset)
  float g_cmaa2_local_contrast;     // CMAA2's local contrast adaptation (its extra sharpness)
  float g_cmaa2_simple_shape_blur;  // CMAA2's simple shape blurriness (its extra sharpness)
  float g_aa_frame_gamma;           // the frame's gamma (frame_gamma.hlsli TW_FRAME_GAMMA): 2.2 AaFrameGamma22; 1 AaFrameLinear; else 2.0
  float4 g_smaa_subsample_indices;  // SMAA T2x: this frame's sample (SMAA 1x: 0)
  float4 g_dlaa_debug;              // DLAA's Debug View (anti_aliasing.hpp Settings debug_view): x the view (5: no view, the
                                    // frame without an upscaler's result stretched to the display), yz the input size;
                                    // w the colour the upscaler gets (upscaler_feed.hpp): 0 linear BT.2020, 1 its square
                                    // root, 2 the scene's own light before the tone mapper (linear BT.709)
  float4 g_aa_reconstruction;       // x: the brightest channel Ray Reconstruction's picture keeps, in the scene's own light
                                    // (aa_dlaa_prepare); 0: no limit, as past the end of hosts' shorter buffers
}

// TAA and SMAA T2x (aa_taa_*.cs): the cameras in the game's register layout (mul(float4(p, 1), m) as its shaders).
cbuffer aa_taa : register(b1)
{
  float4x4 g_taa_view_projection;           // this frame's camera, without the jitter
  float4x4 g_taa_inverse_view_projection;   // this frame's camera as the depth was drawn (jittered)
  float4x4 g_taa_previous_view_projection;  // the last frame's, without the jitter
  float2 g_taa_projection_z;                // this frame's projection _m22, _m32: depth to distance
  float g_taa_history_weight;               // the history's share: 0.5 (SMAA T2x) to 0.97
  float g_taa_reset;                        // 1: no history (first frame, new size)
  float g_taa_sharpening;                   // 0 none
  float2 g_taa_jitter;                      // this frame's: the scene moved by it, in pixels (x right, y down)
  float g_taa_object_motion;                // TAA Motion Vectors on Objects: 1 (t4-t6: what moved this frame)
  float4 g_taa_census;                      // x 1: a traced frame (aa_dlaa_prepare's u3 counts its motion). Past the end of
                                            // the hosts' buffers that stop before it: 0 (D3D11 reads 0 there)
}

// The passes that raise the tone mapper's output to the frame's gamma and take the root back (DLAA's prepare and
// finish, CMAA2's): 2.2 with Gamma Correction on (the swap chain's decode; Attila and Thrones hand it over), else 2.0
// (square and square root). Attila's t00 writes linear (rrbi_ G0): with DLSS Input at Square Root in SDR, and for Ray
// Reconstruction in HDR, they see t00^2 / t00^2.2 and give t00 back (at Linear and the HDR modes' others: AaFrameLinear).
bool AaFrameGamma22()
{
  return g_aa_frame_gamma == 2.2f;
}

// The passes' colour linear, taken as it is: SMAA's edges (their root), CMAA2's, DLSS's, FSR's and XeSS's passes on
// Attila's / Thrones' t00 in the HDR modes (Settings::linear_frame, aaf_ 11-26, aff_ 11-27), and DLSS's and Ray
// Reconstruction's on Attila's in every mode with DLSS Input at Linear. Ours: the constant that
// carries the encoding says it, gamma 1 being linear.
bool AaFrameLinear()
{
  return g_aa_frame_gamma == 1.f;
}

// DLAA's prepare and finish on the lit scene before the tone mapper (upscaler_feed.hpp ColorStage::SCENE_LINEAR): its own
// linear BT.709 light, no matrix (R11G11B10F holds nothing below 0; XeSS asks for BT.709 primaries).
bool AaSceneLight()
{
  return g_dlaa_debug.w == 2.f;
}

float3 AaDecodeFrame22(float3 color)
{
  return sign(color) * pow(abs(color), 2.2f);
}

float3 AaEncodeFrame22(float3 color)
{
  return sign(color) * pow(abs(color), 1.f / 2.2f);
}

#endif  // SRC_GAMES_TWATTILA_AA_HLSLI_
