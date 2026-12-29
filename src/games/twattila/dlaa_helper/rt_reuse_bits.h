/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The bits of ReSTIR GI's passes (rt_gi_bridge.hlsli) and PathConstants::reuse_tests' one, the one list the shaders and
// rt_d3d12.hpp include (C++: twattila::dlaa_helper's constants).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_REUSE_BITS_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_REUSE_BITS_H_

#if defined(__cplusplus)
#include <cstdint>

namespace twattila::dlaa_helper {
#define RT_REUSE_BIT inline constexpr uint32_t
#else
#define RT_REUSE_BIT static const uint
#endif
// RENODX_TW_REUSE_SEEN_LIGHTS_FRAME (tests): HitLight's SeenDiffuseLight picks keyed by the frame as well.
RT_REUSE_BIT REUSE_TEST_SEEN_LIGHTS_FRAME = 16u;
// ReSTIR GI in RTXDI's form (R-2377; rt_gi_bridge.hlsli gi_roles): the reservoir array each pass reads or writes, set: 1
// (RTXDI_GIBufferIndices), the final shading's two parts (RTXDI_GIFinalShadingParameters) and its filter of the shown
// light. Bits 16-28: the neighbour offsets' mask.
RT_REUSE_BIT GI_TEMPORAL_INPUT = 1u;
RT_REUSE_BIT GI_TEMPORAL_OUTPUT = 2u;
RT_REUSE_BIT GI_SPATIAL_INPUT = 4u;
RT_REUSE_BIT GI_SPATIAL_OUTPUT = 8u;
RT_REUSE_BIT GI_FINAL_INPUT = 16u;
RT_REUSE_BIT GI_FINAL_VISIBILITY = 32u;
RT_REUSE_BIT GI_FINAL_MIS = 64u;
RT_REUSE_BIT GI_OBJECT_MOTION = 128u;  // render_motion holds this frame's motion (dlaa_bridge.h RT_SCENE_TRACE_MOTION)
RT_REUSE_BIT GI_OBJECT_DEPTH = 32768u;  // and its z the change of the view depth (dlaa_bridge.h RT_SCENE_MOTION_DEPTH)
RT_REUSE_BIT GI_FILTER_SHOWN = 256u;  // RTX Remix's filter of the light the final shading shows (rt_gi_final.hlsl)
RT_REUSE_BIT GI_FILTER_RECONSTRUCTED = 512u;  // its limits for Ray Reconstruction
RT_REUSE_BIT GI_COPY = 1u << 29;  // the temporal pass writes the reflections' copy (rt_path.hlsli COPY_SET)
#if defined(CONTROL_GI_FRESH)
RT_REUSE_BIT GI_FILTER_FRESH = 1024u;  // tests: RTXDI's firefly replacement in the place of that filter
#endif
#undef RT_REUSE_BIT
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif
// PT DI step 5's G4 (a build option, 0: off): ReSTIR GI's reservoirs in 24 bytes a texel, not 32 (the
// hit's position and sqrt(W) as f16 | M as R32G32B32A32_UINT; the light RGB9E5 and both normals 8 + 8 octahedral as R32G32_UINT).
#define RT_RESERVOIR_COMPACT 0

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_REUSE_BITS_H_
