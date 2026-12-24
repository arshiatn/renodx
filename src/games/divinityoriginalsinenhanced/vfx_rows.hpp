/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// The pixel shaders of the game's effects by VFX Brightness row, and the textures that make a shared one a flame.
// [OURS OP-361: the lists; the form is RTX Remix's (rtx_types.cpp's lists by hash). Made from the materials' names, folders and
// parameters in the game's packs, each pixel shader in one row; only those the game draws with a colour of their own]
namespace divinity::vfx_rows {

enum class Row : uint8_t {
  FIRE,
  GLOW,
  SPELLS,
  SMOKE,
  BLOOD,
  SKY,
  MARKERS,
  PLAYER_LIGHT,
  LOCAL_LIGHT,
};
constexpr size_t ROW_COUNT = 9;

// Torches, flames, burning ground, lava, explosions.
constexpr std::array<uint32_t, 37> FIRE_SHADERS = {
    0x0EF61F29, 0x13754CAD, 0x18EB64B9, 0x1B26FA67, 0x2132F807, 0x2ABD63D4, 0x2F1AC1E1, 0x3209AABB, 0x3E7B3D7D, 0x3F3F52FC,
    0x4AACE280, 0x4DDCB3F2, 0x52315300, 0x5E1A3773, 0x6560024F, 0x665C9D56, 0x69034D64, 0x700689B1, 0x7611F762, 0x80327826,
    0x87D82CC9, 0x8E9C1E68, 0x96F38B57, 0x98F32585, 0x9FDFA4EE, 0xA3CF4F38, 0xA6F47AB7, 0xA77FF0EE, 0xAD262D1E, 0xAFB58362,
    0xBD7115A0, 0xC715C7A1, 0xD4320F1E, 0xD4B28348, 0xEAAB355A, 0xED93F883, 0xF75FFB16,
};

// Halos, sparks, trails, lightning.
constexpr std::array<uint32_t, 46> GLOW_SHADERS = {
    0x01B336FD, 0x06126133, 0x06E4A03B, 0x09C82251, 0x09F55631, 0x0EBC9DC6, 0x0EF15815, 0x186A66F9, 0x1A572C8D, 0x2A148BF6,
    0x2CC31D21, 0x31338E79, 0x323E504A, 0x3D202378, 0x40DA4BE5, 0x5DC773F7, 0x5FD30020, 0x7447EBA3, 0x775DCC67, 0x83AD9CE4,
    0x8DEB833C, 0x93AEBB93, 0x96C91B5E, 0x9FCDCFED, 0xA1C124BF, 0xA9DD4394, 0xAB2159F5, 0xB1397BD8, 0xB3D2B809, 0xB9955DC0,
    0xBAE930D7, 0xC05AF7CC, 0xC87C064F, 0xCC36BA86, 0xD03A4540, 0xD18919B0, 0xD276027D, 0xD749BA8F, 0xD807949F, 0xD9015809,
    0xE33CA0AA, 0xE8D8867E, 0xEC87B0FF, 0xECE26BAE, 0xF3C42FD0, 0xF6BBF0A7,
};

// Shields, curses, ice, beams. Not 0x3E9C4DA5 (Base_DM_SM_NM_AT): a feather effect uses it, and ordinary cut-out scenery too.
constexpr std::array<uint32_t, 133> SPELLS_SHADERS = {
    0x01B02235, 0x02814AD2, 0x08513723, 0x0BF0309F, 0x1143E783, 0x161E9885, 0x164AB4ED, 0x17C0428B, 0x1ACFFB1F, 0x1C349D56,
    0x1D1C7B6D, 0x213E3F43, 0x221FCA75, 0x2251BEFC, 0x22C0DED5, 0x25EE36A4, 0x27B9DDE9, 0x2B5488E6, 0x33472BDF, 0x3729016F,
    0x38B08AD1, 0x3910B89A, 0x3C5856FF, 0x3CB9122D, 0x431D1AC5, 0x45194B91, 0x48D5100B, 0x490162D4, 0x4BC9B66C,
    0x4CC8477D, 0x50D72657, 0x50DE332C, 0x53911748, 0x53AD9273, 0x53FB3722, 0x54A8D78B, 0x54DFFE7D, 0x55FDA7EF, 0x56D9E543,
    0x5B10B490, 0x5C40BE6F, 0x5C6F5503, 0x5EE7C7B9, 0x612DEABD, 0x63BC1224, 0x63C34BB8, 0x64C4D6EF, 0x69057E9E,
    0x707469E3, 0x710D1B37, 0x737FC5A9, 0x7701D8EF, 0x79A81AAD, 0x7A67425C, 0x7AE81457, 0x7B39AD7E, 0x7F2BDAFE, 0x8121A6BC,
    0x823E6959, 0x84AF4954, 0x8572F5D5, 0x86D4A43E, 0x87E47E82, 0x8AB39209, 0x8B225D01, 0x8F0681B0, 0x92E81DB2, 0x953C6F5B,
    0x954312FC, 0x96C8E7C7, 0x983E7193, 0x9916586C, 0x9943F9DE, 0x99A438A6, 0x9BB82FFD, 0x9DBE8587, 0xA1C9448F, 0xA276D735,
    0xA2AD80ED, 0xA2CF6203, 0xA5B24C40, 0xAABB0EE6, 0xAB3C07C1, 0xACC2114B, 0xADBD3E7E, 0xAE13143D, 0xAE5135F2, 0xAF95D15F,
    0xB0113C73, 0xB2A97E7C, 0xB8166C06, 0xBA8E8658, 0xBD70A06E, 0xBDC22DBF, 0xBDEF8640, 0xBE9CE13B, 0xBEFE5192, 0xC2438F34,
    0xC34145D2, 0xC3D3F565, 0xC48973C4, 0xC6678752, 0xC7219CA0, 0xC8866E03, 0xC8E097C4, 0xCB6765F9, 0xCCA19A3D, 0xCCBD3B3C,
    0xCCF9FCD8, 0xCF8E0BB6, 0xD018E807, 0xD5B69D45, 0xD7DE1E2A, 0xDAFDAF0D, 0xDB0BDC21, 0xDBBBCE8C, 0xDC1E08E6, 0xDCEE060B,
    0xE2772B89, 0xE4683CA9, 0xE51F9799, 0xE769F5DC, 0xE7DEE08A, 0xE8D51932, 0xEAE2E916, 0xEBC12C94, 0xEEECCBE9, 0xEFCE8110,
    0xF0F8F347, 0xF84CCC55, 0xFB579433, 0xFBF539D5, 0xFC401D40,
};

// Smoke, dust, clouds, fog, snow.
constexpr std::array<uint32_t, 26> SMOKE_SHADERS = {
    0x07210E83, 0x0F2A09E6, 0x1AA07D08, 0x24BCCD25, 0x2B52DC45, 0x4345AEAD, 0x460E0BAA, 0x47C1F2A0, 0x53A2F6F1, 0x5755FC3A,
    0x5A26F60B, 0x607F11E6, 0x672BFE70, 0x72EE0AAC, 0x8535A263, 0x8B475894, 0x944E3783, 0x9C1A6A73, 0xA9C6FA70, 0xBA711B2A,
    0xD8E3DECE, 0xE6DDAA79, 0xF1B70091, 0xF47883B9, 0xF68F8714, 0xFBFC10F6,
};

// Blood, splashes, oil, poison (rivers and seas are scenery: no row).
constexpr std::array<uint32_t, 45> BLOOD_SHADERS = {
    0x03F0EA4E, 0x066EE300, 0x135FD960, 0x1AC7A5C0, 0x1F2EE50A, 0x1F8DFBB5, 0x2B57FE7D, 0x30A9FAA1, 0x3109C985, 0x3209AE38,
    0x396620C4, 0x495040D7, 0x4A2E6E6B, 0x5429F648, 0x5A6845A1, 0x60AD52F5, 0x63CCC139, 0x6793C28F, 0x6C03431E, 0x73B3F031,
    0x7FCE6422, 0x81C2D409, 0x89832272, 0x8C9738CF, 0x95AF14C6, 0x98250726, 0x9A70ED0F, 0x9D4BCC46, 0xA1AB46AE, 0xA225C0D3,
    0xA99AEAD1, 0xBB5C0FDB, 0xBD8612D3, 0xC03379EC, 0xC56A40DB, 0xC627A9B5, 0xC6F953F3, 0xC825476C, 0xCCEBCD21,
    0xD60AE88C, 0xDE0A6934, 0xE0B70D83, 0xE7BE1A32, 0xF69D0776, 0xFDDA4EB8,
};

// Sky, sun beams; the light shafts (68B1856C, 3147C000, 3D82DEFA) and the god rays (940951FA) added by hand.
constexpr std::array<uint32_t, 19> SKY_SHADERS = {
    0x036C798D, 0x076DF589, 0x30F2C6EA, 0x3147C000, 0x3581F2FB, 0x3D82DEFA, 0x5278F545, 0x679DFE4B, 0x68B1856C, 0x6CCF74F5,
    0x7D4FC2BD, 0x940951FA, 0x992670CA, 0xBC8740D3, 0xBCF87972, 0xE98E9818, 0xEE06A581, 0xEE29C339, 0xFCD145E7,
};

// Circles, targets, chosen bodies.
constexpr std::array<uint32_t, 17> MARKERS_SHADERS = {
    0x2EE7AE3F, 0x3197E2CD, 0x3D55C213, 0x42C40729, 0x846AA631, 0x8956DE81, 0x8BC0D2B8, 0xAF849924, 0xB03ABDD4, 0xBBAC8837,
    0xD088384F, 0xE8958F38, 0xEC12DB2F, 0xEC70753C, 0xECF59E0E, 0xEE86D929, 0xF662FA24,
};

// The light that lamps cast on what is around them, each added to the lit scene (cb0's lightColor is a plain factor of all of it).
// DeferredPointLightShadow: the party's light, and the level's own point lights that cast shadows, while in-game Shadows and Light
// Shadows are on (else the game draws them all with DeferredPointLight, 0xD39E39C8: EoCApp.exe 0x833C20).
constexpr std::array<uint32_t, 1> PLAYER_LIGHT_SHADERS = {0x2F56D195};
// DeferredPointLight, DeferredSpotLight, DeferredSpotLightShadow.
constexpr std::array<uint32_t, 3> LOCAL_LIGHT_SHADERS = {0xD39E39C8, 0x23B84721, 0x7CBAA94E};

// The particle shaders every effect shares: with one of FIRE_TEXTURES in t0 they draw a flame and follow Fire & Torches.
constexpr std::array<uint32_t, 4> SHARED_SHADERS = {0x93AEBB93, 0x9FCDCFED, 0xF1B70091, 0x7447EBA3};

// A level of a fire texture as the game's packs ship it (square): the CRC-32 of its bytes. A lower texture quality may start at
// a lower level: levels 0 to 3, then LowTex.pak's own copy.
struct FireTexture {
  uint32_t size = 0;
  bool alpha = false;  // DXT5, else DXT1
  uint32_t crc32 = 0;
};
constexpr std::array<FireTexture, 50> FIRE_TEXTURES = {{
    // FX_TAF_Fire_2x2_A
    {.size = 256, .alpha = true, .crc32 = 0x9D611D12},
    {.size = 128, .alpha = true, .crc32 = 0xDBE2A706},
    {.size = 64, .alpha = true, .crc32 = 0xD806CFA7},
    {.size = 32, .alpha = true, .crc32 = 0x0342CD4D},
    // FX_TAF_Fire_2x2_B
    {.size = 256, .alpha = true, .crc32 = 0x6FD742E9},
    {.size = 128, .alpha = true, .crc32 = 0x9B7DAE99},
    {.size = 64, .alpha = true, .crc32 = 0xF31AA62D},
    {.size = 32, .alpha = true, .crc32 = 0x50151C80},
    // FX_TA_CandleFire_A
    {.size = 128, .alpha = true, .crc32 = 0xB53E43FE},
    {.size = 64, .alpha = true, .crc32 = 0x393098DF},
    {.size = 32, .alpha = true, .crc32 = 0x5CEC6851},
    {.size = 16, .alpha = true, .crc32 = 0x11EB527A},
    // FX_TA_FireAlpha_B
    {.size = 256, .alpha = true, .crc32 = 0xDCD95625},
    {.size = 128, .alpha = true, .crc32 = 0x0F01A157},
    {.size = 64, .alpha = true, .crc32 = 0xE1C33CF6},
    {.size = 32, .alpha = true, .crc32 = 0x90A4A742},
    // FX_TF_Explosion_5x6_A
    {.size = 1024, .alpha = false, .crc32 = 0x14C6AD61},
    {.size = 512, .alpha = false, .crc32 = 0xA6EED0DF},
    {.size = 256, .alpha = false, .crc32 = 0xFAA50189},
    {.size = 128, .alpha = false, .crc32 = 0x8C4E7E71},
    // FX_TF_FireGlow_2x2_A
    {.size = 256, .alpha = false, .crc32 = 0xA7525CF1},
    {.size = 128, .alpha = false, .crc32 = 0xCF9DE124},
    {.size = 64, .alpha = false, .crc32 = 0x2213EC68},
    {.size = 32, .alpha = false, .crc32 = 0x5F7C8A9C},
    // FX_TF_FireParticles_2X2_A
    {.size = 256, .alpha = false, .crc32 = 0x3F3F0BC4},
    {.size = 128, .alpha = false, .crc32 = 0x99617BE5},
    {.size = 64, .alpha = false, .crc32 = 0xF981D839},
    {.size = 32, .alpha = false, .crc32 = 0xF320CC58},
    // FX_TF_Fire_2X2_B
    {.size = 512, .alpha = false, .crc32 = 0x15A09F56},
    {.size = 256, .alpha = false, .crc32 = 0xF62EA612},
    {.size = 128, .alpha = false, .crc32 = 0x820B996B},
    {.size = 64, .alpha = false, .crc32 = 0x60C4AA96},
    // FX_TF_Fire_2x2_A
    {.size = 512, .alpha = false, .crc32 = 0xCD239A92},
    {.size = 256, .alpha = false, .crc32 = 0xE3B585E9},
    {.size = 128, .alpha = false, .crc32 = 0xB0FD3778},
    {.size = 64, .alpha = false, .crc32 = 0xC239F237},
    // FX_T_FireHalfRing_A
    {.size = 512, .alpha = false, .crc32 = 0x96182A8D},
    {.size = 256, .alpha = false, .crc32 = 0x7D7A6D10},
    {.size = 128, .alpha = false, .crc32 = 0x12768176},
    {.size = 64, .alpha = false, .crc32 = 0x1B477414},
    // FX_TAF_Fire_2x2_A_lowtex
    {.size = 32, .alpha = true, .crc32 = 0xA08A470F},
    // FX_TAF_Fire_2x2_B_lowtex
    {.size = 32, .alpha = true, .crc32 = 0x3AEAEADC},
    // FX_TA_CandleFire_A_lowtex
    {.size = 16, .alpha = true, .crc32 = 0xF17551B2},
    // FX_TA_FireAlpha_B_lowtex
    {.size = 32, .alpha = true, .crc32 = 0x1EABCF2C},
    // FX_TF_Explosion_5x6_A_lowtex
    {.size = 128, .alpha = false, .crc32 = 0x4833EE6B},
    // FX_TF_FireGlow_2x2_A_lowtex
    {.size = 32, .alpha = false, .crc32 = 0x718E4D6B},
    // FX_TF_FireParticles_2X2_A_lowtex
    {.size = 32, .alpha = false, .crc32 = 0x7451F460},
    // FX_TF_Fire_2X2_B_lowtex
    {.size = 64, .alpha = false, .crc32 = 0xF71046E5},
    // FX_TF_Fire_2x2_A_lowtex
    {.size = 64, .alpha = false, .crc32 = 0x677CF63E},
    // FX_T_FireHalfRing_A_lowtex
    {.size = 64, .alpha = false, .crc32 = 0x46ED5830},
}};

}  // namespace divinity::vfx_rows
