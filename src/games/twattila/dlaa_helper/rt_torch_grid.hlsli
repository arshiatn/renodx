/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's own torches by the ground they reach (rt_light_list.hpp TorchGrid), for the smoke's store (rt_smoke_light.hlsl) and the fog
// march (rt_fog_march.hlsl): cell n's are entries starts[n] to starts[n + 1] of the other buffer, each a torch's number in the frame's
// list, in the list's order.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_TORCH_GRID_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_TORCH_GRID_HLSLI_

Buffer<uint> torch_grid_starts : register(t4, space4);
Buffer<uint> torch_grid_torches : register(t5, space4);

static const uint TORCH_GRID_CELLS = 160u;    // rt_light_list.hpp
static const float TORCH_GRID_CELL = 16.f;    // metres

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_TORCH_GRID_HLSLI_
