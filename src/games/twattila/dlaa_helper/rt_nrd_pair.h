/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the pair of NVIDIA's NRD holds this frame (R-2412: the torches and the paths in one REBLUR_DIFFUSE_SPECULAR), its
// front's and finish's flags: the one list rt_nrd_front.hlsl (NRD_FRONT_PAIR), rt_nrd_finish.hlsl (NRD_FINISH_PAIR) and
// nrd_d3d12.hpp include (C++: twattila::dlaa_helper's constants).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_H_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_H_

#if defined(__cplusplus)
#include <cstdint>

namespace twattila::dlaa_helper {
#define NRD_PAIR_BIT inline constexpr uint32_t
#else
#define NRD_PAIR_BIT static const uint
#endif

NRD_PAIR_BIT PAIR_TORCHES = 1u;       // the torches wrote their raw pair this frame
NRD_PAIR_BIT PAIR_PATHS = 2u;         // the bounce holds this frame's paths at the render size
NRD_PAIR_BIT PAIR_PATHS_SHINE = 4u;   // the reflections' texture holds the same paths' shine, with its colour (rt_pt_final.hlsl PT_LOBES and
                                      // PT_SHINE_WHOLE): the front adds it, the finish puts the sum back there; with PAIR_PATHS alone
NRD_PAIR_BIT PAIR_GUIDES = 8u;        // the guides hold this frame's normals and roughness
NRD_PAIR_BIT PAIR_ADD = 16u;          // the paths are added to the torches; off: the paths' light alone, matte and shine [NV: isFirstPass]
NRD_PAIR_BIT PAIR_PACK = 32u;         // NRD's packing, its view depth and normal; off: plain light and metres
NRD_PAIR_BIT PAIR_R11G11B10 = 64u;    // the finish: the addon's light texture is R11G11B10, else R16G16B16A16
NRD_PAIR_BIT PAIR_COMPRESSED = 128u;  // the paths' hit distance is compressed already (rt_path.hlsli NRD_HIT_CLAMP), else metres
NRD_PAIR_BIT PAIR_SQUARED_LOBE = 256u;  // the torches shine by NVIDIA's GGX (rr_specular.hlsli's squared_lobe); off: by the game's own highlight
NRD_PAIR_BIT PAIR_MIRRORS = 512u;     // with PAIR_PATHS_SHINE: the planes hold what this frame's mirrors show (rt_pt_psr.hlsli, PT_NRD's build)
NRD_PAIR_BIT PAIR_STAMP_SHIFT = 16u;  // with it, the front's alone: from this bit on the low 16 of those planes' stamp (PT_PSR_STAMP)

#undef NRD_PAIR_BIT
#if defined(__cplusplus)
}  // namespace twattila::dlaa_helper
#endif

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NRD_PAIR_H_
