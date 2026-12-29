/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which of Attila's buildings, camps and standards are cloth, and where: their models have one shader with all that is solid, and one mesh holds
// awnings and posts alike. So the picture a mesh is painted with tells it, by its content key (hit_texture_pages.hpp KeyOf), and one of seven masks
// says which part of that picture is cloth. [NV: RTX Remix knows a material by its texture's hash and takes its transmittance texture from there,
// rtx_materials.h:1441.] [OURS OP-682: the masks are
// rectangles drawn by eye and by the models' coordinates: the game has no data that says it.]
// Pure: numbers in, numbers out (rt_core.hpp ClothMask makes the pictures).
#pragma once

#include <dxgiformat.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace twattila::cloth_table {

struct Rectangle {
  float left = 0.f;
  float top = 0.f;
  float right = 0.f;
  float bottom = 0.f;
};

// A row's mask, 1 to 7 (0: no cloth), and its rectangles in MASKS at one less.
enum Mask : uint32_t { NONE, LINES, CAMP, GREEK, HUN, WHOLE, DRACO, NOMAD, MASK_NUMBERS };
constexpr size_t MASK_COUNT = MASK_NUMBERS - 1;
constexpr std::array<std::array<Rectangle, 4>, MASK_COUNT> MASKS = {{
    {{{0.f, 0.f, 1.f, 0.5f}, {0.5f, 0.5f, 1.f, 0.75f}, {0.f, 0.75f, 1.f, 1.f}}},
    {{{0.f, 0.f, 1.f, 0.665f}}},
    {{{0.752f, 0.939f, 1.f, 1.f}, {0.728f, 0.882f, 0.752f, 1.f}}},
    {{{0.122f, 0.f, 1.f, 1.f}}},
    {{{0.f, 0.f, 1.f, 1.f}}},
    {{{0.31f, 0.f, 1.f, 0.845f}}},
    {{{0.115f, 0.f, 0.475f, 0.63f}, {0.51f, 0.f, 1.f, 0.32f}, {0.875f, 0.32f, 1.f, 0.62f}, {0.115f, 0.725f, 0.635f, 1.f}}},
}};

// A mask as a picture: BC4, whose blocks lie in a page that is there already (R8 would open one of 16 MB). Ends 255 and 0, each texel one of the two.
constexpr uint32_t MASK_SIZE = 256;
constexpr uint32_t MASK_BLOCKS = MASK_SIZE / 4;
constexpr uint32_t BLOCK_BYTES = 8;
inline std::array<uint64_t, size_t{MASK_BLOCKS} * MASK_BLOCKS> BlocksOf(uint32_t mask) {
  std::array<uint64_t, size_t{MASK_BLOCKS} * MASK_BLOCKS> blocks;
  blocks.fill(0xFFu);
  for (uint32_t row = 0; row < MASK_SIZE; ++row) {
    for (uint32_t column = 0; column < MASK_SIZE; ++column) {
      const float u = (static_cast<float>(column) + 0.5f) / MASK_SIZE;
      const float v = (static_cast<float>(row) + 0.5f) / MASK_SIZE;
      const bool cloth = std::ranges::any_of(MASKS.at(mask - 1), [&](const Rectangle& part) { return u >= part.left && u < part.right && v >= part.top && v < part.bottom; });
      if (!cloth) {
        blocks[((row / 4) * MASK_BLOCKS) + (column / 4)] |= uint64_t{1} << (16 + (3 * (((row % 4) * 4) + (column % 4))));
      }
    }
  }
  return blocks;
}

// A picture as a texture setting loads it: its first mips left out at the lower ones, so each picture has a row for each of its first four.
struct Row {
  uint64_t key = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  DXGI_FORMAT family = DXGI_FORMAT_UNKNOWN;  // hit_textures.h FamilyOf's: the game reads them as sRGB
  uint32_t mips = 0;
  Mask mask = NONE;
};
constexpr std::array<Row, 67> ROWS = {{
    {.key = 0x00C2093BA18D35EC, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0x035BE07F37424A7B, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = NOMAD},
    {.key = 0x17528E644898525C, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x1CF03683D8CF59BC, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = GREEK},
    {.key = 0x1DAA70F90ED07F0F, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0x1FCC438889B6BC46, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x2D0DF119DF84B67C, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x3028E6BEB551E569, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = NOMAD},
    {.key = 0x30F3506135A4D6D8, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x3511F5A89EA9855A, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x3AB55843CB2C1FA2, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HUN},
    {.key = 0x3BB04B6C9C41097E, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0x3CABADC29D4A985E, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0x449E3D53842D97E2, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x45CCC369330B2D94, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0x488F545737320C28, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x4A7B440BC1BE1562, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x4C37062C348898FA, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = CAMP},
    {.key = 0x4D891A795C6D8692, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = NOMAD},
    {.key = 0x53D98DE344462E71, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = NOMAD},
    {.key = 0x575160E68E25F3A4, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = GREEK},
    {.key = 0x5CA98D2A018A42EA, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = NOMAD},
    {.key = 0x679FF3F9786BACE7, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 11, .mask = GREEK},
    {.key = 0x6899C8556B6CBD11, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = NOMAD},
    {.key = 0x6E8DE039903B48D7, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0x7418FAC56E828CE8, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x74618138F43FBA6E, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = GREEK},
    {.key = 0x761728DF539BFF70, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = GREEK},
    {.key = 0x77CF151191AC4661, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x78E9C926A0D8827D, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0x80ED37001654D246, .width = 256, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HUN},
    {.key = 0x8447E4C187765940, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0x849FBF6A6FB8BFD6, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = NOMAD},
    {.key = 0x87CBADA1F983D030, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = DRACO},
    {.key = 0x8BD4870045D3164D, .width = 2048, .height = 4096, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 13, .mask = GREEK},
    {.key = 0x90150CC1DCCBF1D5, .width = 1024, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HUN},
    {.key = 0x90A17417892FFAEA, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x9215F1B364AF1EAB, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = NOMAD},
    {.key = 0x9244144F4D3F1B2A, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x9D5C80F94AB14732, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = NOMAD},
    {.key = 0xA554004CCF1021D7, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0xA6789145155ACB61, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xA6FC03B9CE562A17, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0xA901F3080B317650, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = LINES},
    {.key = 0xAC9EB5CC5E570EBC, .width = 128, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HUN},
    {.key = 0xADC2A886C8710C11, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 12, .mask = GREEK},
    {.key = 0xAF0937666EA89245, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0xB63E196D782F5957, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = LINES},
    {.key = 0xBAFCD510E33ACBA6, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = CAMP},
    {.key = 0xBB14D237407BDDB0, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xCCAC34B520229036, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xD08057E20B2F7222, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0xD6292E6B66F4E838, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xD8AE3A82D3FCC797, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xDA2591A13BC048BE, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = NOMAD},
    {.key = 0xDCCDCF12189E497E, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = CAMP},
    {.key = 0xE35E67668A889851, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xE4AB292DF4A60EC2, .width = 256, .height = 512, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 10, .mask = GREEK},
    {.key = 0xE6B10AB79B75EBA8, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = CAMP},
    {.key = 0xECC924004A724052, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = DRACO},
    {.key = 0xECF32CE8550F2526, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = NOMAD},
    {.key = 0xF18D7B30F85D07DF, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0xF1AEE5879FD33728, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = DRACO},
    {.key = 0xF5BACE9439791E1A, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0xF994F618704AED3E, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0xFE574A816F99D462, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = DRACO},
    {.key = 0xFEBE43D591F86113, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = LINES},
}};
static_assert(std::ranges::is_sorted(ROWS, std::ranges::less{}, &Row::key));

// Whether a texture of this shape can be one of them at all: the others are never hashed for it.
constexpr bool Fits(uint32_t width, uint32_t height, DXGI_FORMAT family, uint32_t mips) {
  return std::ranges::any_of(ROWS, [&](const Row& row) { return row.width == width && row.height == height && row.family == family && row.mips == mips; });
}
// Its mask by its content, NONE: not one of them.
constexpr Mask MaskOf(uint64_t key, uint32_t width, uint32_t height, DXGI_FORMAT family, uint32_t mips) {
  const auto* const row = std::ranges::lower_bound(ROWS, key, std::ranges::less{}, &Row::key);
  return (row != ROWS.end() && row->key == key && row->width == width && row->height == height && row->family == family && row->mips == mips) ? row->mask : NONE;
}

}  // namespace twattila::cloth_table
