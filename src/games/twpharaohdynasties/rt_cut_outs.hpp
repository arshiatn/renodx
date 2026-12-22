/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>

#include "../twattila/rt_core.hpp"

namespace twpharaohdynasties::rt_cut_outs {

// 1 (always; no player row): the soldiers' and branches' cut-outs in the rays. 0 leaves them solid, for timing the rays with and
// without the holes: ReShade.ini's [renodx] RayTracedCutOutsTest=0, read at start.
inline float soldiers_and_branches_row = 1.f;

// The soldiers' materials discard below 128 / 255 (fx__weighted and its variants: alpha - 0.501961 < 0), some below 0.5
// (marked "0.5"). One limit for all of them, as a vertex shader's row carries it: at a texel of an 8-bit alpha the two limits
// cut the same, and between texels they differ by half a step (0.002).
inline const twattila::rt_scene::MaskLimit SOLDIER_LIMIT = twattila::rt_scene::LimitAt(128.f / 255.f);

// 1ACBD907's and 6A599241's alpha-tested materials and the feathers' (sorted): each discards where t_diffuse (t0, or its slot).w is below 0.5 at TEXCOORD1.xy
// (the vertex's TEXCOORD0.xy, the VS's o2) without the game's MSAA, the helper's cut-out (LEAF_ALPHA_CUTOFF 0.5); captured with
// that UV (rt_capture_rigid_default_cut_out, rt_capture_rigid_standard_cut_out). WARP on the game's bytes:
// tools\tw\warp_tests\pharaoh\cut_out_v52, trees_v58. 6A599241's with no such run are its other G-buffer builds with the
// same test at the same UV (12-22, read from every build's bytes).
// The soldiers' and branches' (12-22; weighted* and rigidbranch_v3): the G-buffer, z-prefill and directional shadow shaders that cut by a
// texture's alpha at TEXCOORD1.xy, every build in the shader packs; twattila/pixel_coverage.hpp's ClassifyCoverage over the games'
// bytes gives this list and test\tw_cut_outs holds the two against each other. Not listed: the point lights' shadow shaders (another
// vertex shader), the game's MSAA (no rays under it), overlays and the UI's (no G-buffer draws). A branch's own test blends its
// diffuse map toward the burnt one's as its tree burns; the rays read the diffuse map alone: a burning tree keeps its unburnt outline.
inline constexpr std::array<twattila::rt_scene::PixelMask, 154> CUT_OUT_MASKS = {{
    {.pixel_shader = 0x0119F5B9, .slot = 1},  // rigid_default_alpha_test
    {.pixel_shader = 0x026EEDC9},  // weightedwithdirtburn ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x04732520},  // rigidwithdecalmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x049052DD},  // weightedwithdecaldirt ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x065853B2},  // weightedwithdirt ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x0829A510},  // rigidwithdecaldirtmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x091728D4},  // rigidtileddirtmapmesh gbuffer_shroud
    {.pixel_shader = 0x0942C7E2},  // rigidwithdecalbloodmesh gbuffer_alpha_test
    {.pixel_shader = 0x0BA62108},  // rigidanisotropic gbuffer_shroud
    {.pixel_shader = 0x0BB87D87},  // weightedwithdecal ps40_gbuffer_skin
    {.pixel_shader = 0x0C416326},  // weightedwithblood ps40_shadow_dismember
    {.pixel_shader = 0x1073B675, .slot = 1},  // weighted2_tinted_metal_emissive_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x11D34684},  // weightedwithdirt ps40_gbuffer_skin
    {.pixel_shader = 0x155C3360},  // rigidanisotropic gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x18309ACA},  // weightedwithdirt ps40_gbuffer_skin_slm
    {.pixel_shader = 0x1866ACB4},  // weightedwithblood ps40_gbuffer_skin_slm
    {.pixel_shader = 0x1B0C7673},  // rigidwithdecalbloodmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x1CF8683B},  // weightedwithburn ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x1D9ACAA4},  // weightedwithburn ps40_gbuffer
    {.pixel_shader = 0x1E69A798},  // weighted ps40_gbuffer
    {.pixel_shader = 0x2442336E},  // rigidwithdecaldirtbloodmesh gbuffer_shroud
    {.pixel_shader = 0x246D4945},  // rigid_default_alpha_colorise
    {.pixel_shader = 0x2696891A},  // rigidstandardblood gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x29D4A4CD},  // rigidstandardfire gbuffer_shroud
    {.pixel_shader = 0x2FA1F53D},  // rigidstandardfire gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x32E73E78},  // weightedwithdirtblood ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x356C3BBE, .slot = 1},  // weighted4_tinted_metal_emissive_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x37865EB5},  // weightedwithdirtburn ps40_gbuffer_skin
    {.pixel_shader = 0x3B7663A6},  // weighted ps40_gbuffer_unlit
    {.pixel_shader = 0x3C6A13D4},  // weightedwithdecal ps40_gbuffer
    {.pixel_shader = 0x3DAB7C30},  // weightedwithdecalburn ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x41BBD689},  // rigidwithdecaldirtburnmesh gbuffer_alpha_test
    {.pixel_shader = 0x41D51277},  // weightedwithdecaldirt ps40_gbuffer
    {.pixel_shader = 0x42BA1C8C},  // rigidwithdirtmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x42D3AF6F, .slot = 4},  // weighted2_faction_colours_skin_emissive_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x4B9BDD76},  // fx__rigidstandard gbuffer_alpha_test (6A599241)
    {.pixel_shader = 0x4C25E186},  // weighted ps_pixel_selection_alpha_test
    {.pixel_shader = 0x4C856C52, .slot = 4},  // weighted4_ethereal_standard_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x4D2B5934},  // rigidstandardblood gbuffer_alpha_test
    {.pixel_shader = 0x4D3682D3},  // rigidtileddirtmapfiremesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x4E04B806},  // weightedwithdirt ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x500732D6},  // weightedwithdirt ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x505CB71D},  // weightedwithdirtblood ps40_gbuffer_skin
    {.pixel_shader = 0x5277CF9F},  // phar_rigid_battle_cloth_wind
    {.pixel_shader = 0x53FD3B84},  // weighted ps40_shadow
    {.pixel_shader = 0x5456F01A, .slot = 1},  // weighted2_faction_colours_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x548544A8},  // weighted4_fur_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x54C2DF6E},  // weightedwithdirtburn ps40_gbuffer
    {.pixel_shader = 0x5551892C},  // weightedwithdirtburn ps40_gbuffer_skin_slm
    {.pixel_shader = 0x55C6E321},  // rigidwithdirtbloodmesh gbuffer_alpha_test
    {.pixel_shader = 0x55FF3EB0},  // weightedwithdecalblood ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x57010A09},  // weightedwithdirtblood ps40_gbuffer
    {.pixel_shader = 0x577E80C7},  // rigidwithdecaldirtbloodmesh gbuffer_alpha_test
    {.pixel_shader = 0x5EC82E75},  // rigidwithdirtmesh gbuffer_shroud
    {.pixel_shader = 0x60FFDE16},  // weightedwithdecaldirtblood ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x61D9D32D, .slot = 1},  // weighted2_faction_colours_skin_emissive_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x63178E33},  // rigidbranch_v3 ps40_gbuffer_zprefill, 0.5
    {.pixel_shader = 0x63E44B58},  // weighted ps40_gbuffer_no_faction_colour_shroud_mask
    {.pixel_shader = 0x6740EFAC},  // rigidambientmapmesh gbuffer_shroud
    {.pixel_shader = 0x6870EBEE},  // weighted ps40_gbuffer_skin
    {.pixel_shader = 0x68F852F5},  // rigidtileddirtmapfiremesh gbuffer_shroud
    {.pixel_shader = 0x6CC683AD},  // rigidwithdirtburnmesh gbuffer_alpha_test
    {.pixel_shader = 0x6CDF5931, .slot = 4},  // weighted2_tinted_metal_skin_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x6DA4277B},  // rigidtileddirtmapmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x70A839BB, .slot = 4},  // weighted4_tinted_metal_emissive_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x7238B4DF},  // rigidanisotropic gbuffer_alpha_test
    {.pixel_shader = 0x73232895},  // weightedwithdecaldirt ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x7550C192},  // rigidambientmapmesh gbuffer_alpha_test (6A599241)
    {.pixel_shader = 0x76168222},  // rigidwithdecalmesh gbuffer_shroud
    {.pixel_shader = 0x76726BC7, .slot = 1},  // weighted2_default_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x77048CF2, .slot = 7},  // weighted_standard_2_ageing ps_main_gbuffer, 0.5
    {.pixel_shader = 0x77F9C565},  // rigidwithdirtburnmesh gbuffer_shroud
    {.pixel_shader = 0x7D42E36E},  // weightedwithdirtblood ps40_gbuffer_skin_slm
    {.pixel_shader = 0x7E23AFF7},  // weightedwithdecalblood ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x7E3A21B9},  // rigidstandardblood gbuffer_shroud
    {.pixel_shader = 0x80E0B75B},  // rigidstandardfire gbuffer_alpha_test
    {.pixel_shader = 0x81931C18},  // rigidstandard gbuffer_alpha_test_shroud_fizzle_oblique_tris (6A599241)
    {.pixel_shader = 0x81AFE1FE},  // rigidwithdirtbloodmesh gbuffer_shroud
    {.pixel_shader = 0x81DC6760},  // weightedwithdecaldirtburn ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x81F365A3},  // weightedwithdirt ps40_gbuffer
    {.pixel_shader = 0x830ACBA5},  // weightedwithdecaldirt ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x8398B6E0},  // rigidwithdecaldirtmesh gbuffer_alpha_test
    {.pixel_shader = 0x8469298A},  // rigidbranch_v3 ps40_shadow, 0.5
    {.pixel_shader = 0x8BC848D3},  // weighted ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x8CDBD65E},  // weightedwithdecalblood ps40_gbuffer
    {.pixel_shader = 0x8D2063A5},  // weighted2_default_alpha ps_directional_shadow, 0.5
    {.pixel_shader = 0x8E895B9B, .slot = 1},  // weighted2_ethereal_standard ps_main_gbuffer, 0.5
    {.pixel_shader = 0x8F9F9AC6},  // weightedwithdirtblood ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x900A1A15},  // rigidwithdecalmesh gbuffer_alpha_test
    {.pixel_shader = 0x910E8B96},  // rigidwithdecaldirtmesh gbuffer_shroud
    {.pixel_shader = 0x91A60AC0},  // weightedwithblood ps40_gbuffer_skin
    {.pixel_shader = 0x99FF909F},  // weightedwithdecal ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x9C3BF04B},  // weightedwithdecaldirt ps40_gbuffer_skin_slm
    {.pixel_shader = 0x9CE6CBE7},  // rigidwithdirtbloodmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x9DF25283},  // weightedwithdecaldirt ps40_gbuffer_skin
    {.pixel_shader = 0xA064F952},  // weightedwithdecaldirtblood ps40_gbuffer
    {.pixel_shader = 0xA1FDD509, .slot = 1},  // rigid_ethereal_standard
    {.pixel_shader = 0xA575D79C},  // rigidtileddirtmapmesh gbuffer_alpha_test
    {.pixel_shader = 0xA76DDB7B},  // rigidambientmapfiremesh gbuffer_shroud
    {.pixel_shader = 0xA7B78BE5, .slot = 5},  // weighted_standard_2 / _4_feather_helmets
    {.pixel_shader = 0xA8399D60, .slot = 8},  // weighted_standard_2_feather_helmets_blood
    {.pixel_shader = 0xAB35669D},  // weighted ps40_gbuffer_skin_slm
    {.pixel_shader = 0xAB51AA60},  // weightedwithburn ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0xAC279A1B},  // phar_rigid_default_alpha
    {.pixel_shader = 0xAD6906C9},  // rigidwithdecalbloodmesh gbuffer_shroud
    {.pixel_shader = 0xB0672873},  // rigidambientmapfiremesh gbuffer_alpha_test
    {.pixel_shader = 0xB34D7EDD, .slot = 2},  // phar_standard_dynamic
    {.pixel_shader = 0xB3E1A83E},  // weightedwithdecaldirtblood ps40_gbuffer_skin
    {.pixel_shader = 0xB50D4F41},  // phar_rigid_default_alpha_colorize
    {.pixel_shader = 0xB5A92FE7},  // rigidwithdirtburnmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xB67583A8},  // weightedwithblood ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0xB87E0393},  // rigid_default_alpha
    {.pixel_shader = 0xB8B33F81},  // weightedwithdecaldirtblood ps40_gbuffer_skin_slm
    {.pixel_shader = 0xB9012FAA, .slot = 4},  // weighted2_faction_colours_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0xB991F967},  // weightedwithdecaldirtburn ps40_gbuffer
    {.pixel_shader = 0xBAF00E3A},  // weightedwithdecal ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0xBBE38206},  // weightedwithburn ps40_gbuffer_skin
    {.pixel_shader = 0xBC7F615F, .slot = 4},  // weighted_standard_2_feather
    {.pixel_shader = 0xBC811DA8, .slot = 7},  // weighted_standard_2_ageing_embedded ps_main_gbuffer, 0.5
    {.pixel_shader = 0xBD6B8EE9},  // weightedwithburn ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0xBD6C63DE},  // rigidstandard gbuffer_shroud (6A599241)
    {.pixel_shader = 0xBEAC97BD},  // rigidwithdirtmesh gbuffer_alpha_test
    {.pixel_shader = 0xBFC42F69, .slot = 4},  // weighted2_tinted_metal_emissive_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0xC04F4771},  // weightedwithdecalblood ps40_gbuffer_skin_slm
    {.pixel_shader = 0xC06459B3, .slot = 1},  // weighted2_tinted_metal_skin_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0xC14AF31B, .slot = 4},  // weighted2_default_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0xC1536410},  // weightedwithburn ps40_gbuffer_skin_slm
    {.pixel_shader = 0xC26B34EF},  // rigidwithdecaldirtburnmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xC461ECF5},  // weightedwithdirtburn ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0xCC33FAA4},  // weighted ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0xCF00C23D},  // weightedwithdirtblood ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0xCF652010},  // rigidwithdecaldirtbloodmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xD2B3A3F7, .slot = 7},  // weighted_standard_2_feather_blood
    {.pixel_shader = 0xD6C3D52D},  // weightedwithblood ps40_gbuffer
    {.pixel_shader = 0xD78DA928},  // weightedwithblood ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0xDAF12C63},  // weightedwithdecalblood ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0xDB91C7E1, .slot = 4},  // weighted4_ethereal_standard_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0xDBF99E08},  // weightedwithdecal ps40_gbuffer_skin_slm
    {.pixel_shader = 0xDC81838B},  // weightedwithblood ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0xDF84F4F6},  // weightedwithdirtburn ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0xE00D0893},  // rigidstandard gbuffer_unlit
    {.pixel_shader = 0xE0826AA1},  // weightedwithdecalburn ps40_gbuffer
    {.pixel_shader = 0xE1A35F4C},  // rigidambientmapfiremesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xE1EA3EBB},  // weighted2_default_alpha_blood ps_directional_shadow, 0.5
    {.pixel_shader = 0xE2DA65D0},  // rigidbranch_v3 ps40_gbuffer, 0.5
    {.pixel_shader = 0xE36E9B2F},  // rigidambientmapmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xE918945B},  // weightedwithdecalblood ps40_gbuffer_skin
    {.pixel_shader = 0xE9547F72},  // weightedwithdecal ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0xEA3EB3AB},  // rigidwithdecaldirtburnmesh gbuffer_shroud
    {.pixel_shader = 0xECBE3D68},  // rigidtileddirtmapfiremesh gbuffer_alpha_test
    {.pixel_shader = 0xF048EF03},  // weightedwithdecaldirtblood ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0xF142B52D},  // weighted ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0xF4132A8A},  // weightedwithdecaldirtblood ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0xFFBFD71A, .slot = 8},  // weighted_standard_4_feather_helmets_blood
}};
static_assert(std::ranges::is_sorted(CUT_OUT_MASKS, {}, &twattila::rt_scene::PixelMask::pixel_shader));

}  // namespace twpharaohdynasties::rt_cut_outs
