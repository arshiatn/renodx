/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_RYSESONOFROME_CONTACT_DEPTH_HLSLI_
#define SRC_RYSESONOFROME_CONTACT_DEPTH_HLSLI_

// The depth Bend Studio's shadows march (contact_depth, contact_setup): a projection's, near 0, far 1, from Ryse's linear one
// (distance / far): far / (far - near) x (1 - near / distance). The near plane as a share of the far one, whatever the
// game's: Bend's window is a share of the depth left to the far plane and its rays are straight in any such depth, so it
// only has to lie before everything drawn (2^-16: 0.12 m of 8 km).
static const float CONTACT_NEAR = 1.f / 65536.f;
// The depth at infinity, a sun's.
static const float CONTACT_DEPTH_AT_INFINITY = 1.f / (1.f - CONTACT_NEAR);

#endif  // SRC_RYSESONOFROME_CONTACT_DEPTH_HLSLI_
