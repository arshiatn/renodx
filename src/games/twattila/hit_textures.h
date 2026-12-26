/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The hit materials' textures (R-2386, d_hit_materials_1220.md W2), what the add-on (hit_texture_pages.hpp), the helper
// (dlaa_helper/rt_hit_textures.hpp) and their shaders share. A texture is named by an id from the add-on's first sight of
// it to its end; the helper's table gives each id's descriptor.
#ifndef RENODX_TWATTILA_HIT_TEXTURES_H_
#define RENODX_TWATTILA_HIT_TEXTURES_H_

#ifdef __cplusplus
#include <dxgiformat.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#endif

#define HIT_TEXTURE_NONE 0u
// Remix's texture limit [RX rtx\pass\common_binding_indices.h:69 SAMPLER_FEEDBACK_MAX_TEXTURE_COUNT].
#define HIT_TEXTURE_COUNT 65535u
// Texture feedback: samples a level of a texture of the reference size [RX ibid. :70-71].
#define HIT_TEXTURE_REFERENCE_SIZE_LOG2 15u
#define HIT_TEXTURE_FEEDBACK_LEVELS 16u

// One id's row in the helper's table (written on the GPU, in the list that made the texture whole).
struct HitTextureEntry {
#ifdef __cplusplus
  uint32_t descriptor = 0;  // its SRV in the heap
  uint32_t first_mip = 0;   // the finest mip it holds, of the game's texture
  uint32_t mips = 0;        // the game's texture's; 0: nothing to read yet, the reader takes its fallback
  uint32_t size = 0;        // the game's texture's width | height << 16
#else
  uint descriptor;
  uint first_mip;
  uint mips;
  uint size;
#endif
};

#ifdef __cplusplus
namespace twattila::hit_textures {

constexpr uint32_t BLOCK_VERSION = 4;

// A page's kind: a texture both processes open, one mip, one slice. Route (a): the game's own bytes, a 4 x 4 block as one
// whole number of its bits [MS "Block Compression", "Format Conversion using Direct3D 10.1"; nf-d3d11-id3d11devicecontext-
// copysubresourceregion.md:119, :123], formats on Microsoft's extended shareable list [direct3d-11-1-features.md:174-226].
// Route (b): decoded, where (a)'s probe fails on a PC; route (a) sends the game's own RGBA8 and R8 textures in the same two kinds.
enum PageKind : uint32_t { PAGE_BLOCK_64, PAGE_BLOCK_128, PAGE_BGRA8, PAGE_BGRX8, PAGE_DECODED_RGBA8, PAGE_DECODED_R8, PAGE_KINDS };
struct PageShape {
  DXGI_FORMAT format;
  uint32_t width;  // in units: a page's texel, a block of the game's texture or a texel of it
  uint32_t height;
  uint32_t unit_bytes;
  uint32_t unit_texels;  // the unit's side in the game's texels
};
constexpr std::array<PageShape, PAGE_KINDS> PAGES = {{
    {DXGI_FORMAT_R16G16B16A16_UINT, 1024, 1024, 8, 4},
    {DXGI_FORMAT_R32G32B32A32_UINT, 1024, 1024, 16, 4},
    {DXGI_FORMAT_B8G8R8A8_UNORM, 2048, 2048, 4, 1},
    {DXGI_FORMAT_B8G8R8X8_UNORM, 2048, 2048, 4, 1},
    {DXGI_FORMAT_R8G8B8A8_TYPELESS, 4096, 1024, 4, 1},
    {DXGI_FORMAT_R8_TYPELESS, 4096, 4096, 1, 1},
}};
constexpr uint32_t ROUTE_NONE = 0;     // (c): off, said once
constexpr uint32_t ROUTE_BYTES = 1;    // (a)
constexpr uint32_t ROUTE_DECODED = 2;  // (b)
constexpr bool OnRoute(uint32_t kind, uint32_t route) { return route == ROUTE_DECODED ? kind >= PAGE_DECODED_RGBA8 : route == ROUTE_BYTES; }

// The game view's format -> the page kind on route (a) and the TYPELESS format of the helper's texture; PAGE_KINDS: no page.
struct Family {
  PageKind kind = PAGE_KINDS;
  DXGI_FORMAT typeless = DXGI_FORMAT_UNKNOWN;
};
constexpr Family FamilyOf(DXGI_FORMAT view) {
  switch (view) {
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC1_UNORM_SRGB:      return {PAGE_BLOCK_64, DXGI_FORMAT_BC1_TYPELESS};
    case DXGI_FORMAT_BC4_UNORM:           return {PAGE_BLOCK_64, DXGI_FORMAT_BC4_TYPELESS};
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC2_UNORM_SRGB:      return {PAGE_BLOCK_128, DXGI_FORMAT_BC2_TYPELESS};
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC3_UNORM_SRGB:      return {PAGE_BLOCK_128, DXGI_FORMAT_BC3_TYPELESS};
    case DXGI_FORMAT_BC5_UNORM:           return {PAGE_BLOCK_128, DXGI_FORMAT_BC5_TYPELESS};
    case DXGI_FORMAT_BC7_UNORM:
    case DXGI_FORMAT_BC7_UNORM_SRGB:      return {PAGE_BLOCK_128, DXGI_FORMAT_BC7_TYPELESS};
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return {PAGE_BGRA8, DXGI_FORMAT_B8G8R8A8_TYPELESS};
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB: return {PAGE_BGRX8, DXGI_FORMAT_B8G8R8X8_TYPELESS};
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return {PAGE_DECODED_RGBA8, DXGI_FORMAT_R8G8B8A8_TYPELESS};
    case DXGI_FORMAT_R8_UNORM:            return {PAGE_DECODED_R8, DXGI_FORMAT_R8_TYPELESS};
    // Through the decode pass on either route, its alpha read as .x: D3D11 copies within one format group alone.
    case DXGI_FORMAT_A8_UNORM:            return {PAGE_DECODED_R8, DXGI_FORMAT_R8_TYPELESS};
    default:                              return {};
  }
}
constexpr bool IsSrgb(DXGI_FORMAT view) {
  return view == DXGI_FORMAT_BC1_UNORM_SRGB || view == DXGI_FORMAT_BC2_UNORM_SRGB || view == DXGI_FORMAT_BC3_UNORM_SRGB
         || view == DXGI_FORMAT_BC7_UNORM_SRGB || view == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || view == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB
         || view == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
}

constexpr uint32_t Side(uint32_t side, uint32_t mip) { return std::max(1u, side >> mip); }
constexpr uint32_t Units(uint32_t texels, uint32_t unit_texels) { return (texels + unit_texels - 1) / unit_texels; }

// The mips a texture always has: at or below 64 x 64 [OURS: Remix takes an asset's own minimum, rtx_texture.cpp:183-197,
// which a game texture does not carry]; without D3D12's UnalignedBlockTexturesSupported at least down from its last mip of
// whole blocks, which a block texture's first mip must be there.
constexpr uint32_t FirstOfMinimum(uint32_t width, uint32_t height, uint32_t mips, uint32_t unit_texels, bool unaligned_blocks) {
  uint32_t first = 0;
  while (first + 1 < mips && std::max(Side(width, first), Side(height, first)) > 64) {
    if (!unaligned_blocks && (Side(width, first + 1) % unit_texels != 0 || Side(height, first + 1) % unit_texels != 0)) break;
    ++first;
  }
  return first;
}

// Mips that follow each other in one box of a page: the first at its left, the others in a column beside it.
struct Box {
  uint32_t width = 0;
  uint32_t height = 0;
};
constexpr Box MipUnits(uint32_t width, uint32_t height, uint32_t mip, uint32_t unit_texels) {
  return {Units(Side(width, mip), unit_texels), Units(Side(height, mip), unit_texels)};
}
// `place` (null: not asked): where `mip` lies in the box of `mips` mips from `first` on.
constexpr Box RunBox(uint32_t width, uint32_t height, uint32_t first, uint32_t mips, uint32_t unit_texels, uint32_t mip = 0,
                     std::array<uint32_t, 2>* place = nullptr) {
  const Box top = MipUnits(width, height, first, unit_texels);
  Box beside;
  for (uint32_t next = first + 1; next < first + mips; ++next) {
    const Box units = MipUnits(width, height, next, unit_texels);
    if (place != nullptr && mip == next) *place = {top.width, beside.height};
    beside.width = std::max(beside.width, units.width);
    beside.height += units.height;
  }
  if (place != nullptr && mip == first) *place = {0, 0};
  return {top.width + beside.width, std::max(top.height, beside.height)};
}

// The add-on's: a texture's first sight, and again with every role that asks for more than the ones before it.
constexpr uint32_t DEFINE_KEEP_TOP = 1;     // an opacity source in one of its roles: its mip 0 stays (Remix's canDemote false)
constexpr uint32_t DEFINE_ONE_CHANNEL = 2;  // read as one channel in all of its roles: R8 on route (b)
// Read where no sample is counted, in one of its roles: as long as it is in the scene it needs all its mips, the budget alone cuts them
// [RX rtx_texture_manager.cpp:909-929 "A pass without sampler feedback", of its terrain baker's textures: rtx_terrain_baker.cpp:144-147].
constexpr uint32_t DEFINE_EVERY_MIP = 4;
struct Define {
  uint32_t id = HIT_TEXTURE_NONE;
  uint32_t size = 0;  // width | height << 16
  uint32_t mips = 0;
  uint32_t view_format = 0;  // the game's SRV's
  uint32_t flags = 0;
};
// The add-on's: bytes in a page. Whole mips `first_mip` .. + `mips` - 1 in one RunBox, or the part of one mip.
struct Run {
  uint32_t id = HIT_TEXTURE_NONE;
  uint32_t version = 0;       // the content's: one more with every write of the game's
  uint8_t target_first = 0;   // the finest mip of the texture these bytes are for
  uint8_t first_mip = 0;
  uint8_t mips = 0;
  uint8_t whole_update = 0;   // 1: every mip of `target_first` on, at this version, is in this frame's list
  uint16_t page_x = 0;        // units
  uint16_t page_y = 0;
  uint16_t part_x = 0;        // of mip `first_mip`, units; a part only with `mips` 1
  uint16_t part_y = 0;
  uint16_t part_width = 0;    // 0: whole
  uint16_t part_height = 0;
};
// The add-on's: samples of `sampled` count for `related` too [RX rtx_texture_manager.cpp:1338-1357].
struct Relation {
  uint32_t sampled = HIT_TEXTURE_NONE;
  uint32_t related = HIT_TEXTURE_NONE;
};
// The helper's: the mips it is to hold, from `first_mip` on, and those it has, from `held_first` on (the texture's number of
// mips: none of the bytes as they are now). `first_mip` .. `held_first` - 1 are to be sent, whatever went before. It says both
// with every change, also of a load it dropped: Remix finds a texture whose uploaded or queued mips are not the wanted ones in
// every frame and loads it whole at the wanted size [RX rtx_texture_manager.cpp:938-941, :1465-1470]; here the add-on, which
// has the bytes, only hears of it.
struct Want {
  uint32_t id = HIT_TEXTURE_NONE;
  uint16_t first_mip = 0;
  uint16_t held_first = 0;
};

// The first mips of new textures a list brings, the others with the next ones [RX rtx_texture_manager.cpp:426-429
// MAX_TEXTURE_UPLOADS_PER_FRAME, "to avoid stutter": its background thread's, :561]; until then a hit takes its role's fallback.
// The opacity sources (DEFINE_KEEP_TOP) all come with their first list: without them a surface has no holes [RX :1577-1579
// preloadTextureAsset, :493-513 queueAdd: every new texture's smallest mip at once, no limit].
constexpr uint32_t MAX_FIRST_TEXTURES = 32;
constexpr uint32_t MAX_DEFINES = 2048;
constexpr uint32_t MAX_RUNS = 8192;
constexpr uint32_t MAX_RELEASES = 2048;
constexpr uint32_t MAX_RELATIONS = 8192;
constexpr uint32_t MAX_WANTS = 2048;
constexpr uint32_t MAX_FORGOTTEN = 2048;

// A mapping of its own beside the bridge's, made by the add-on as the cluster sets' is: hosts and helpers without it stay as
// they are. The helper answers a request before its worker records it, so a list may still be unread when the game's next frame comes:
// it names the request that carries it (`value`), no other one looks at it, and the add-on writes the next one only once this one was
// looked at (`looked`). So neither part is read while the other side writes it, and no list is read before the pages it speaks of.
struct ToHelper {
  uint64_t value = 0;    // the bridge's value (dlaa_bridge Shared::value) of the request that carries this list; written last
  uint32_t session = 0;  // the helper's `session` this list is for (another: ignored)
  uint32_t serial = 0;   // one more with every list
  uint32_t epoch = 0;    // one more with every page writer that starts from nothing (its device made again): so does the helper
  uint32_t route = ROUTE_NONE;
  uint32_t pages_serial = 0;  // the runs' pages, which the helper opens by PageName; another number with new ones
  uint32_t next_serial = 0;   // the pages that are to follow them (0: none): opened beside the lists that still use these
  uint32_t next_kinds = 0;    // bits 1 << PageKind: the kinds there is one of
  // The game process's own video memory in use (DXGI_QUERY_VIDEO_MEMORY_INFO::CurrentUsage, asked there): the helper's own
  // query does not see it [OURS: Remix is in the game's process, so its number holds the game's, rtx_texture_manager.cpp:1640].
  uint64_t game_bytes = 0;
  uint32_t define_count = 0;
  uint32_t run_count = 0;
  uint32_t release_count = 0;
  uint32_t relation_count = 0;
  std::array<Define, MAX_DEFINES> defines = {};
  std::array<Run, MAX_RUNS> runs = {};
  std::array<uint32_t, MAX_RELEASES> releases = {};  // ids no draw used for RECENT_FRAMES: nothing more can be sent of them
  std::array<Relation, MAX_RELATIONS> relations = {};
};
struct ToAddon {
  uint32_t session = 0;  // the texture manager's (0: none yet); another one: it has nothing
  uint32_t serial = 0;   // the last list it took
  uint32_t looked = 0;   // the last list it looked at, taken or not; written last
  uint32_t unaligned_blocks = 0;
  uint32_t probe_done = 0;    // bits 1 << PageKind: compared
  uint32_t probe_passed = 0;  // bits 1 << PageKind: every byte equal
  uint32_t next_open = 0;     // `next_serial` once all of its pages are open here
  uint32_t want_count = 0;
  uint32_t forgotten_count = 0;
  uint32_t textures = 0;
  uint64_t budget_bytes = 0;
  uint64_t used_bytes = 0;
  uint64_t missing_samples = 0;  // reads of a texture with nothing resident, the last frame counted
  std::array<Want, MAX_WANTS> wants = {};
  std::array<uint32_t, MAX_FORGOTTEN> forgotten = {};  // released ids whose copy went: theirs to use again
};
struct Block {
  uint32_t version = BLOCK_VERSION;
  uint32_t bytes = 0;
  ToHelper to_helper;
  ToAddon to_addon;
};

inline std::wstring BlockName(uint32_t game_process) { return L"Local\\RenoDX_TW_DLAA_" + std::to_wstring(game_process) + L"_textures"; }

// The pages go by name, not by handle: a handle's number stays in the block after the helper closed it, and a second texture
// manager in the same process would open and close whatever has that number by then.
inline std::wstring PageName(uint32_t game_process, uint32_t pages_serial, uint32_t kind) {
  return BlockName(game_process) + L"_page_" + std::to_wstring(pages_serial) + L"_" + std::to_wstring(kind);
}

// The probes (one a page kind, ids below FIRST_ID): a texture of known bytes sent as any other, which the helper compares.
constexpr uint32_t FIRST_ID = 1 + PAGE_KINDS;
constexpr uint32_t PROBE_SIZE = 64;
constexpr uint32_t PROBE_MIPS = 7;
constexpr uint32_t PROBE_LISTS = 60;  // a probe without an answer after so many lists that were read has failed
constexpr uint8_t ProbeByte(uint32_t kind, uint32_t mip, uint32_t offset) {
  uint32_t value = ((kind + 1) * 0x9E3779B1u) ^ ((mip + 1) * 0x85EBCA77u) ^ (offset * 0xC2B2AE3Du);
  value ^= value >> 15;
  value *= 0x2C1B3C6Du;
  return static_cast<uint8_t>(value >> 24);
}

}  // namespace twattila::hit_textures

#endif  // __cplusplus
#endif  // RENODX_TWATTILA_HIT_TEXTURES_H_
