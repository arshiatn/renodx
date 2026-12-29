/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <algorithm>
#include <cstdint>

// The one scratch buffer of a request's top level and of the placing pass in front of it (rt_d3d12.hpp PlacedRoom::tlas_scratch;
// test/tw_kept_casters proves it on the card).
namespace twattila::dlaa_helper {

// rt_place's dedupe scratch for `capacity` placed instances: a table entry's owner, an item's slot and an entry's check (12 bytes) and
// their share of the groups' and blocks' 16 bytes (one a 64 and a 4096 items) under 13 bytes an entry, twice the capacity of them; a
// block's rounding and the blocks' counter in 32. Behind it the far trees' cards placed and their largest radius, 16 bytes (ScratchCards).
inline constexpr uint64_t PlaceCardsOffset(uint32_t capacity) { return 32 + (uint64_t{capacity} * 2 * 13); }
inline constexpr uint64_t PlaceScratchBytes(uint32_t capacity) { return PlaceCardsOffset(capacity) + 16; }

// Both from the buffer's start, one behind the other with a UAV barrier between them: rt_place writes all it reads anew each request, and a
// build expects nothing in its scratch (DirectX-Specs Raytracing.md:4110; a UAV barrier holds shaders and builds alike:
// D3D12EnhancedBarriers.md:651-674). One scratch as large as its largest user is NVIDIA's form [NV: vk_lod_clusters 5da505b
// renderer_raytrace_clusters_lod.cpp:348-378, :2197, :2228-2229; RTX Remix a437ee8 rtx_accel_manager.cpp:445-487, :2351-2360].
// [OURS OP-541: one of the users is a shader; theirs are builds, for neither has a pass that places instances with a table of its own].
// `top_level`: the driver's answer for the top level's build; a driver may answer less than the placing takes.
inline constexpr uint64_t TopScratchBytes(uint64_t top_level, uint32_t capacity) { return std::max(top_level, PlaceScratchBytes(capacity)); }

}  // namespace twattila::dlaa_helper
