/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the pair of NVIDIA's NRD holds this frame (R-2412: the torches and the paths in one REBLUR_DIFFUSE_SPECULAR), its
// front's and finish's flags (rt_nrd_front.hlsl NRD_FRONT_PAIR, rt_nrd_finish.hlsl NRD_FINISH_PAIR; rt_d3d12.hpp sends them).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_HLSLI_

static const uint PAIR_TORCHES = 1u;       // the torches wrote their raw pair this frame
static const uint PAIR_PATHS = 2u;         // the bounce holds this frame's paths at the render size
static const uint PAIR_PATHS_SHINE = 4u;   // the paths' shine is in the raw pair's second texture
static const uint PAIR_GUIDES = 8u;        // the guides hold this frame's normals and roughness
static const uint PAIR_ADD = 16u;          // the paths are added to the torches; off: the matte light is the paths' alone [NV: isFirstPass]
static const uint PAIR_PACK = 32u;         // NRD's packing, its view depth and normal; off: plain light and metres
static const uint PAIR_R11G11B10 = 64u;    // the finish: the addon's light texture is R11G11B10, else R16G16B16A16

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_HLSLI_
