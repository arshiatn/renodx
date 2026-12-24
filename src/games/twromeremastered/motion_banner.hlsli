/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's banners (motion_banner.vs, motion_banner_match.cs): the room of a frame and what a banner's draw leaves for the
// next one.
#ifndef SRC_GAMES_TWROMEREMASTERED_MOTION_BANNER_HLSLI_
#define SRC_GAMES_TWROMEREMASTERED_MOTION_BANNER_HLSLI_

static const uint BANNERS = 256u;

// Row 3's xyz: where it stands.
struct BannerMatrix {
  float4 rows[4];
};
struct BannerInfo {
  uint group;         // the same indices and pictures (0: none)
  uint cloth;         // bytes: its draw's vertices in t_last_cloth
  uint cloth_count;
  uint cloth_stride;
};

#endif  // SRC_GAMES_TWROMEREMASTERED_MOTION_BANNER_HLSLI_
