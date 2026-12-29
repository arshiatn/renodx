/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which of Attila's buildings, camps and standards are cloth, and where: their models have one shader with all that is solid, and one mesh holds
// awnings and posts alike. So the picture a mesh is painted with tells it, by its content key (hit_texture_pages.hpp KeyOf), and one of 21 masks
// says which part of that picture is cloth. [NV: RTX Remix knows a material by its texture's hash and takes its transmittance texture from there,
// rtx_materials.h:1441.] [OURS OP-682: the masks are
// rectangles drawn by eye and by the models' coordinates: the game has no data that says it.]
// From HANGING on they are for the banners of The Dawnless Days. A picture whose cloth has holes where a model shows it has no row: cloth has no alpha test here.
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

// A row's mask, 1 to 21 (0: no cloth), and its rectangles in MASKS at one less.
enum Mask : uint32_t { NONE, LINES, CAMP, GREEK, HUN, WHOLE, DRACO, NOMAD, LABARUM, PENNANT,
                       HANGING, CART, DWARF, VIKING, RAVEN, SCOTS, WELSH, EREBOR, IRON, ORC, OROCARNI, EAGLE, MASK_NUMBERS };
constexpr size_t MASK_COUNT = MASK_NUMBERS - 1;
constexpr std::array<std::array<Rectangle, 5>, MASK_COUNT> MASKS = {{
    {{{0.f, 0.f, 1.f, 0.5f}, {0.5f, 0.5f, 1.f, 0.75f}, {0.f, 0.75f, 1.f, 1.f}}},
    {{{0.f, 0.f, 1.f, 0.665f}}},
    {{{0.752f, 0.939f, 1.f, 1.f}, {0.728f, 0.882f, 0.752f, 1.f}}},
    {{{0.122f, 0.f, 1.f, 1.f}}},
    {{{0.f, 0.f, 1.f, 1.f}}},
    {{{0.31f, 0.f, 1.f, 0.845f}}},
    {{{0.115f, 0.f, 0.475f, 0.63f}, {0.51f, 0.f, 1.f, 0.32f}, {0.875f, 0.32f, 1.f, 0.62f}, {0.115f, 0.725f, 0.635f, 1.f}}},
    {{{0.125f, 0.f, 0.713f, 0.38f}, {0.165f, 0.38f, 0.275f, 0.53f}, {0.365f, 0.38f, 0.475f, 0.53f}, {0.565f, 0.38f, 0.675f, 0.53f}, {0.118f, 0.603f, 0.805f, 0.652f}}},
    {{{0.432f, 0.486f, 1.f, 1.f}}},
    {{{0.3f, 0.f, 1.f, 1.f}}},
    {{{0.f, 0.f, 1.f, 0.976f}}},
    {{{0.f, 0.f, 0.79f, 1.f}, {0.79f, 0.2f, 1.f, 1.f}}},
    {{{0.552f, 0.f, 1.f, 0.845f}}},
    {{{0.562f, 0.088f, 0.98f, 0.7f}, {0.595f, 0.7f, 0.98f, 0.77f}, {0.63f, 0.77f, 0.98f, 0.92f}}},
    {{{0.445f, 0.f, 1.f, 1.f}}},
    {{{0.487f, 0.f, 1.f, 0.85f}, {0.385f, 0.47f, 0.487f, 0.64f}}},
    {{{0.22f, 0.f, 0.6f, 1.f}}},
    {{{0.f, 0.f, 0.6f, 1.f}}},
    {{{0.25f, 0.f, 0.75f, 1.f}}},
    {{{0.f, 0.275f, 0.907f, 1.f}, {0.07f, 0.205f, 0.19f, 0.275f}, {0.27f, 0.205f, 0.46f, 0.275f}, {0.53f, 0.205f, 0.9f, 0.275f}}},
    {{{0.5f, 0.5f, 0.849f, 0.797f}}},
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
constexpr std::array<Row, 235> ROWS = {{
    {.key = 0x00C2093BA18D35EC, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0x02A8B9039157365D, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0x02C3EEDD91A261E0, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x035BE07F37424A7B, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = NOMAD},
    {.key = 0x049A5133D201B7C4, .width = 256, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = OROCARNI},
    {.key = 0x065BE0FE9BBE9DF7, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0x07B9CDA4A7FB736B, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x08E3BA08E63B1279, .width = 64, .height = 32, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 7, .mask = VIKING},
    {.key = 0x09E345B0ECC9FF7C, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = EREBOR},
    {.key = 0x0A4AD6009EE5F148, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x0D569B0406DA6F43, .width = 2048, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = HANGING},
    {.key = 0x0DEE456119F7ACA6, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0x0EDBD08490EEA96E, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = EREBOR},
    {.key = 0x0F56A24EEA4ABED1, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x10337BFE60DBD009, .width = 64, .height = 32, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 7, .mask = RAVEN},
    {.key = 0x1111C57E277B9CAD, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = EREBOR},
    {.key = 0x1159B9C5DC0A8751, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0x151E72D689F3FC12, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0x17528E644898525C, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x18C2F2795DCF5526, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x1A670F7384D5FF3D, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = VIKING},
    {.key = 0x1C4D9889AF47ABC2, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x1CF03683D8CF59BC, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = GREEK},
    {.key = 0x1D56682C38809BC4, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0x1DAA70F90ED07F0F, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0x1EA46EBD6EABDD16, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0x1FCC438889B6BC46, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x21DB22C13543869E, .width = 128, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = PENNANT},
    {.key = 0x277B49DB615FCD40, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LABARUM},
    {.key = 0x2CB8ADC3649FA51E, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = EAGLE},
    {.key = 0x2D0DF119DF84B67C, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x3028E6BEB551E569, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = NOMAD},
    {.key = 0x303B6F5DA9CCC527, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0x30F3506135A4D6D8, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x3166059C363D0DFB, .width = 64, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = PENNANT},
    {.key = 0x31A6464730375AF1, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = SCOTS},
    {.key = 0x343154C2B0DB09B0, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x3511F5A89EA9855A, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x3AB55843CB2C1FA2, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HUN},
    {.key = 0x3B2785AC4402B6BC, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0x3BB04B6C9C41097E, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0x3C01D13266400533, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x3CABADC29D4A985E, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0x3D94F758BFD1C150, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0x3E27E7A1DF52A80E, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = IRON},
    {.key = 0x3EDF8931D701357E, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0x3F55FE31A94B93E3, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = ORC},
    {.key = 0x3FB568271E7CD9C9, .width = 128, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WELSH},
    {.key = 0x3FFF3A1910A3067A, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = VIKING},
    {.key = 0x41591F5A9DC2CC20, .width = 64, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 7, .mask = SCOTS},
    {.key = 0x429ABF12B826A8C3, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0x447F3491407E2DA2, .width = 128, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = VIKING},
    {.key = 0x449E3D53842D97E2, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x45CCC369330B2D94, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0x45DF2D5E2D1C581E, .width = 256, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WELSH},
    {.key = 0x45F8EA14DE52DBE0, .width = 128, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = PENNANT},
    {.key = 0x487EBA7B9E3043A5, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0x488F545737320C28, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x48DFA100A26A493C, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0x4998F525381F6987, .width = 256, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = VIKING},
    {.key = 0x4A7B440BC1BE1562, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x4C37062C348898FA, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = CAMP},
    {.key = 0x4D0D768E5E406362, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x4D891A795C6D8692, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = NOMAD},
    {.key = 0x515E4BCF7C68BE77, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0x5214771644739F22, .width = 128, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = OROCARNI},
    {.key = 0x536EA5DD1FCAA8FD, .width = 2048, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = ORC},
    {.key = 0x5387F7CABA1DEF4B, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x53D98DE344462E71, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = NOMAD},
    {.key = 0x53DC0F46BE09CA0E, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x55E4EC88C0EDC1C6, .width = 128, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = VIKING},
    {.key = 0x575160E68E25F3A4, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = GREEK},
    {.key = 0x580F97FFEF323EF8, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x5ABEB87A2F0767E1, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0x5BD909A8189F7FCD, .width = 256, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = PENNANT},
    {.key = 0x5C81A8DF7B7C3A80, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0x5CA98D2A018A42EA, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = NOMAD},
    {.key = 0x5E4E58BFFDF01B41, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = VIKING},
    {.key = 0x5E4EF38346BFDB51, .width = 32, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = PENNANT},
    {.key = 0x6091910155297630, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = EAGLE},
    {.key = 0x614AFE9F7A2D3CE3, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0x65355AE51731B5D5, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0x679FF3F9786BACE7, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 11, .mask = GREEK},
    {.key = 0x6899C8556B6CBD11, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = NOMAD},
    {.key = 0x68D992D45713FBD2, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0x6948B1766ED4E337, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0x69B22122B6FBE08A, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x69D33887B14881E6, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0x6BA660E87040882E, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = DWARF},
    {.key = 0x6CE4F3A5E633F47F, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x6E537692900A24B0, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = ORC},
    {.key = 0x6E8DE039903B48D7, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0x7418FAC56E828CE8, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x74618138F43FBA6E, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = GREEK},
    {.key = 0x7470A17408B81CCA, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x74B154C261D3077C, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 11, .mask = CART},
    {.key = 0x761728DF539BFF70, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = GREEK},
    {.key = 0x762B21ABA4F9B22E, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = IRON},
    {.key = 0x77CF151191AC4661, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x78E9C926A0D8827D, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0x7AD6FB1C01AFD041, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x7C4C2F7754AC496D, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x7D124A6A17BCC016, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = ORC},
    {.key = 0x7D198F6411DF40F8, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = ORC},
    {.key = 0x7E22AB1C10AEDCAD, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0x80ED37001654D246, .width = 256, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HUN},
    {.key = 0x8208B0C3D1D64D27, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0x82CE58D025E3E019, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = DWARF},
    {.key = 0x8447E4C187765940, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0x849FBF6A6FB8BFD6, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = NOMAD},
    {.key = 0x84F28243B88A3B75, .width = 128, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = VIKING},
    {.key = 0x84F812D89AC2ECC7, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0x870B3E81499B0ABD, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0x87CBADA1F983D030, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = DRACO},
    {.key = 0x8A28751BE7BD5E2A, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x8B65D68F4DD54DDA, .width = 64, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 7, .mask = WHOLE},
    {.key = 0x8BD4870045D3164D, .width = 2048, .height = 4096, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 13, .mask = GREEK},
    {.key = 0x8C6D4EACDC75A440, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0x8C953919A0A3911D, .width = 32, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = PENNANT},
    {.key = 0x8CD8FDB43254AC26, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = RAVEN},
    {.key = 0x8F5CC5D4F021ED33, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0x900518EAA4B98B84, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = DWARF},
    {.key = 0x90150CC1DCCBF1D5, .width = 1024, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HUN},
    {.key = 0x90A17417892FFAEA, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0x9215F1B364AF1EAB, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = NOMAD},
    {.key = 0x9244144F4D3F1B2A, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0x92A8ECB576CB6E17, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0x92EB1A893BA162D1, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = SCOTS},
    {.key = 0x934F19FFC55B9816, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0x9379DB50E690FFAE, .width = 1024, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = VIKING},
    {.key = 0x93BEC7429258F949, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0x946DF102410BDD4A, .width = 256, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = RAVEN},
    {.key = 0x9A0567743CE7232A, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = IRON},
    {.key = 0x9A9F51F83CFC28B6, .width = 64, .height = 32, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 7, .mask = VIKING},
    {.key = 0x9BBF23937B449847, .width = 128, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = RAVEN},
    {.key = 0x9D5C80F94AB14732, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = NOMAD},
    {.key = 0x9D6B587BEE16021A, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0xA056ABF7B330CE72, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = SCOTS},
    {.key = 0xA0C263E678A14CA0, .width = 64, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 7, .mask = EAGLE},
    {.key = 0xA2B5E32D23C12336, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0xA39192E44C451DD1, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0xA4A64AB0D15B06A5, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0xA554004CCF1021D7, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0xA658C411FDD4F6E6, .width = 128, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = VIKING},
    {.key = 0xA6789145155ACB61, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xA6FC03B9CE562A17, .width = 64, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = LINES},
    {.key = 0xA901F3080B317650, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = LINES},
    {.key = 0xAB6CE2108F362EDC, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0xABD704FC2BE070C4, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0xAC9EB5CC5E570EBC, .width = 128, .height = 64, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HUN},
    {.key = 0xAD115F500CCA2869, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0xADC2A886C8710C11, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 12, .mask = GREEK},
    {.key = 0xAF0937666EA89245, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LINES},
    {.key = 0xB2A1936933DC29F4, .width = 256, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = VIKING},
    {.key = 0xB3010EECD02C2B29, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0xB3B2DA1F6F780BEA, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0xB4AB2A651829F21B, .width = 64, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = PENNANT},
    {.key = 0xB6089D6BC1B98633, .width = 256, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = VIKING},
    {.key = 0xB609815EAB7F9438, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0xB63E196D782F5957, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = LINES},
    {.key = 0xBAFCD510E33ACBA6, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = CAMP},
    {.key = 0xBB14D237407BDDB0, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xBD5CAA5FB8220D92, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0xBDBFE8FD141846C1, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LABARUM},
    {.key = 0xBF3BE24AE9E046F2, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0xC0B26EBF99E801C8, .width = 2048, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = ORC},
    {.key = 0xC0CC36AE11740FBA, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WELSH},
    {.key = 0xC34664DB6F890C70, .width = 64, .height = 32, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 7, .mask = WELSH},
    {.key = 0xC3BB7FC45F70FC30, .width = 256, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = PENNANT},
    {.key = 0xC3C9427FF0847EAD, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0xC489B486785C22D2, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = IRON},
    {.key = 0xC4E223CA63159221, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0xC55EDEBD3C57D816, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0xC5D2CB88E4F3B02B, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0xC76099BE1E9250E1, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = OROCARNI},
    {.key = 0xC7BC99EADAEF1796, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0xC8750136CAA6AE88, .width = 64, .height = 32, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 7, .mask = VIKING},
    {.key = 0xC876BD335F0AC5C3, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0xCA1CF36A18AB9B1C, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0xCB26EFC1B21165DF, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = EAGLE},
    {.key = 0xCCAC34B520229036, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xCD77D9FA1668C932, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0xCE19EF53C55F0007, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LABARUM},
    {.key = 0xD08057E20B2F7222, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0xD0ACFD79F736F065, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0xD192D019D3E9ED77, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0xD21E49200693A0C2, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0xD2F29E61835D2184, .width = 2048, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = ORC},
    {.key = 0xD3D9447A52E0C178, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = HANGING},
    {.key = 0xD6292E6B66F4E838, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xD6457FD8242B4B53, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0xD6D833C7135725F1, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0xD71DCC100EE028C3, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = ORC},
    {.key = 0xD85BC4DEEAC1EA70, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = ORC},
    {.key = 0xD8AE3A82D3FCC797, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xD8FE416C87993731, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0xDA2591A13BC048BE, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = NOMAD},
    {.key = 0xDB86101FBA761E68, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = HANGING},
    {.key = 0xDCCDCF12189E497E, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = CAMP},
    {.key = 0xDD74583AFA1F57BC, .width = 128, .height = 128, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 8, .mask = CART},
    {.key = 0xDF424AE47AA18782, .width = 512, .height = 512, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 10, .mask = CART},
    {.key = 0xE03113157AA73D0A, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = WHOLE},
    {.key = 0xE25CD986AD155266, .width = 2048, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = HANGING},
    {.key = 0xE2E883F04EEAAF33, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0xE35E67668A889851, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = LINES},
    {.key = 0xE4AB292DF4A60EC2, .width = 256, .height = 512, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 10, .mask = GREEK},
    {.key = 0xE4CA640B300004CB, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0xE6B10AB79B75EBA8, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = CAMP},
    {.key = 0xEA2E440B55816734, .width = 512, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = VIKING},
    {.key = 0xEB3479898F0C8CAE, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0xEBCF8751427B24C5, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = ORC},
    {.key = 0xEC114B855BD61CA3, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = EREBOR},
    {.key = 0xEC5A00470C0F007D, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0xECC924004A724052, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = DRACO},
    {.key = 0xECF32CE8550F2526, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = NOMAD},
    {.key = 0xED200E17E67E5291, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = HANGING},
    {.key = 0xEF8B33521B6BB0BA, .width = 256, .height = 256, .family = DXGI_FORMAT_BC3_TYPELESS, .mips = 9, .mask = CART},
    {.key = 0xF18D7B30F85D07DF, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0xF1AEE5879FD33728, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = DRACO},
    {.key = 0xF2B2E83CF9938195, .width = 128, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 8, .mask = DWARF},
    {.key = 0xF2DB3523AB681BF4, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = WHOLE},
    {.key = 0xF2FB8E269A6E468D, .width = 512, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = ORC},
    {.key = 0xF3DF3E4A59D33E3D, .width = 256, .height = 128, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = VIKING},
    {.key = 0xF453EBA14759F72A, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = ORC},
    {.key = 0xF4D1063E1866D2A6, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LABARUM},
    {.key = 0xF5BACE9439791E1A, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0xF61B1AA54A496684, .width = 1024, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = OROCARNI},
    {.key = 0xF94488F924B01EAB, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE},
    {.key = 0xF994F618704AED3E, .width = 128, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = LINES},
    {.key = 0xF9B62DD6A3793E88, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0xFC5D2ADF9D8FD437, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
    {.key = 0xFD8715E2ADA3897C, .width = 256, .height = 256, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 9, .mask = WHOLE},
    {.key = 0xFE574A816F99D462, .width = 256, .height = 512, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 10, .mask = DRACO},
    {.key = 0xFEBE43D591F86113, .width = 1024, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = LINES},
    {.key = 0xFFB78877E6A9223F, .width = 1024, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = HANGING},
}};
static_assert(std::ranges::is_sorted(ROWS, std::ranges::less{}, &Row::key));

// Whether a texture of this shape can be one of them at all: the others are never hashed for it.
constexpr bool Fits(uint32_t width, uint32_t height, DXGI_FORMAT family, uint32_t mips) {
  return std::ranges::any_of(ROWS, [&](const Row& row) { return row.width == width && row.height == height && row.family == family && row.mips == mips; });
}
// Its mask by its content, NONE: not one of them.
constexpr Mask MaskOf(uint64_t key, uint32_t width, uint32_t height, DXGI_FORMAT family, uint32_t mips) {
  const auto row = std::ranges::lower_bound(ROWS, key, std::ranges::less{}, &Row::key);
  return (row != ROWS.end() && row->key == key && row->width == width && row->height == height && row->family == family && row->mips == mips) ? row->mask : NONE;
}

}  // namespace twattila::cloth_table
