/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>

#include "../twattila/rt_core.hpp"

namespace twtroy::rt_cut_outs {

// 1 (always; no player row): the soldiers' and branches' cut-outs in the rays. 0 leaves them solid, for timing the rays with and
// without the holes: ReShade.ini's [renodx] RayTracedCutOutsTest=0, read at start.
inline float soldiers_and_branches_row = 1.f;

// The soldiers' materials discard below 128 / 255 (fx__weighted and its variants: alpha - 0.501961 < 0), some below 0.5
// (marked "0.5"). One limit for all of them, as a vertex shader's row carries it: at a texel of an 8-bit alpha the two limits
// cut the same, and between texels they differ by half a step (0.002).
inline const twattila::rt_scene::MaskLimit SOLDIER_LIMIT = twattila::rt_scene::LimitAt(128.f / 255.f);

// B057851F's alpha-tested materials (sorted): each discards where t0.w x the fade (v6.w) is below 0.5 at TEXCOORD1.xy (the
// vertex's TEXCOORD0.xy, the VS's o2), the helper's cut-out (LEAF_ALPHA_CUTOFF 0.5); captured with that UV
// (rt_capture_rigid_standard_cut_out; every G-buffer build with that test, 12-22). A96ACBCB's two: t_diffuse at t1, the same
// UV (rt_capture_rigid_default_cut_out). Pharaoh's CUT_OUT_MASKS' twins; 8A83B40C 472 of session 3's captures.
// The soldiers' and branches' (12-22; weighted* and rigidbranch_v3): the G-buffer, z-prefill and directional shadow shaders that cut by a
// texture's alpha at TEXCOORD1.xy, every build in the shader packs; twattila/pixel_coverage.hpp's ClassifyCoverage over the games'
// bytes gives this list and test\tw_cut_outs holds the two against each other. Not listed: the point lights' shadow shaders (another
// vertex shader), the game's MSAA (no rays under it), overlays and the UI's (no G-buffer draws). A branch's own test blends its
// diffuse map toward the burnt one's as its tree burns; the rays read the diffuse map alone: a burning tree keeps its unburnt outline.
inline constexpr std::array<twattila::rt_scene::PixelMask, 125> CUT_OUT_MASKS = {{
    {.pixel_shader = 0x05EAFAA6},  // weightedwithdecaldirt ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x06D4B927},  // weightedwithdirtblood ps40_gbuffer
    {.pixel_shader = 0x0A9CB3C4},  // weightedwithdirt ps40_gbuffer
    {.pixel_shader = 0x0BD328F9},  // weighted ps40_gbuffer_no_faction_colour_shroud_mask
    {.pixel_shader = 0x0E432140},  // weightedwithdecaldirtburn ps40_gbuffer
    {.pixel_shader = 0x0E926194},  // weightedwithdirtburn ps40_gbuffer_skin_slm
    {.pixel_shader = 0x10198808},  // weightedwithdecaldirtblood ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x12CB8C69},  // weightedwithdecal ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x1458696F},  // weightedwithburn ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x149679E1},  // weightedwithdirtburn ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x14E86E65},  // weightedwithdecaldirt ps40_gbuffer_skin
    {.pixel_shader = 0x159767EB, .slot = 4},  // weighted2_faction_colours_skin_emissive_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x17BA8C1E, .slot = 4},  // weighted2_tinted_metal_skin_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x18A8AF9B},  // rigidstandard gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x1915FDDD},  // weightedwithburn ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x1B2A55BF},  // weightedwithdecalblood ps40_gbuffer_skin
    {.pixel_shader = 0x1C0705F6},  // rigidambientmapground gbuffer_shroud, rigidambientmapmesh gbuffer_alpha_test
    {.pixel_shader = 0x1E487C77},  // weightedwithdecaldirtblood ps40_gbuffer_skin_slm
    {.pixel_shader = 0x1EA3ED49},  // weightedwithblood ps40_gbuffer_skin_slm
    {.pixel_shader = 0x203A5F63},  // weightedwithdirt ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x2740AF5B},  // rigidwithdecaldirtburnmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x2816A385, .slot = 1},  // weighted2_tinted_metal_emissive_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x2908AB9F},  // weightedwithdecalblood ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x29F5F4EF},  // weighted ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x2ABF3446},  // weightedwithdirtblood ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x2B74FE82},  // weightedwithdirtburn ps40_gbuffer_skin
    {.pixel_shader = 0x2EAD490F},  // weightedwithblood ps40_shadow_dismember
    {.pixel_shader = 0x2EB83140},  // weightedwithdecal ps40_gbuffer_skin_slm
    {.pixel_shader = 0x2F169FAB},  // weightedwithdirt ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x3052AB6F},  // rigidstandardblood gbuffer_shroud
    {.pixel_shader = 0x320B7078},  // weightedwithdirtburn ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x3265D8E5},  // weighted ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x3441B60A, .slot = 4},  // weighted2_tinted_metal_emissive_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x348A40D9},  // weightedwithdirtburn ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x34E6F3D3},  // rigidwithdirtburnmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x36A9A33D},  // rigidwithdirtmesh gbuffer_alpha_test
    {.pixel_shader = 0x38F07E6C},  // rigidwithdecaldirtburnmesh gbuffer_shroud
    {.pixel_shader = 0x3A9F8C94},  // weightedwithdecalburn ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x3B1D3F8C},  // weighted2_default_alpha ps_directional_shadow, 0.5
    {.pixel_shader = 0x3B6A4672},  // rigidwithdecaldirtmesh gbuffer_shroud
    {.pixel_shader = 0x41C3D791, .slot = 4},  // weighted4_tinted_metal_emissive_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x43793905},  // weightedwithblood ps40_gbuffer
    {.pixel_shader = 0x469E2F75, .slot = 1},  // weighted2_default_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x47E77F7B},  // weightedwithdecaldirtblood ps40_gbuffer
    {.pixel_shader = 0x48269CCD, .slot = 4},  // weighted2_faction_colours_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x48F65A8C},  // rigidwithdecalmesh gbuffer_shroud
    {.pixel_shader = 0x4CB9747C, .slot = 1},  // weighted4_tinted_metal_emissive_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x4F874F8A},  // weightedwithdecalblood ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x502CB241},  // rigidanisotropic gbuffer_shroud
    {.pixel_shader = 0x5305ED1D},  // weightedwithdecaldirt ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0x54D9F70F},  // weighted ps_pixel_selection_alpha_test
    {.pixel_shader = 0x54EB9F70, .slot = 1},  // rigid_ethereal_standard (A96ACBCB)
    {.pixel_shader = 0x558CB1BB},  // rigidtileddirtmapfiremesh gbuffer_shroud
    {.pixel_shader = 0x5F26C5BD, .slot = 1},  // weighted2_tinted_metal_skin_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x6078F642},  // weighted4_fur_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x62B3382F},  // weightedwithdirt ps40_gbuffer_skin_slm
    {.pixel_shader = 0x63460185},  // rigidwithdirtbloodmesh gbuffer_shroud
    {.pixel_shader = 0x657E2C63},  // rigidwithdirtmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x6783C2A0},  // weightedwithdecal ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0x6B0152EF, .slot = 1},  // rigid_default_alpha (A96ACBCB)
    {.pixel_shader = 0x6BA5ACE4},  // weighted ps40_gbuffer_unlit
    {.pixel_shader = 0x6C7749F4},  // weightedwithdecal ps40_gbuffer_skin
    {.pixel_shader = 0x6E9BA25B},  // weightedwithdecalblood ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x76989841},  // rigidwithdirtburnmesh gbuffer_shroud
    {.pixel_shader = 0x78C5F24F, .slot = 1},  // weighted2_faction_colours_skin_emissive_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0x7B53D21C},  // weightedwithdecal ps40_gbuffer
    {.pixel_shader = 0x7D0E3E82},  // weightedwithdecalblood ps40_gbuffer
    {.pixel_shader = 0x7D2AD980, .slot = 4},  // weighted4_ethereal_standard_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x7DFE6BEF},  // rigidbranch_v3 ps40_gbuffer_zprefill, 0.5
    {.pixel_shader = 0x80144B92, .slot = 4},  // weighted2_default_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0x821E33D7},  // weighted ps40_gbuffer
    {.pixel_shader = 0x826B7301, .slot = 1},  // weighted2_ethereal_standard ps_main_gbuffer, 0.5
    {.pixel_shader = 0x8469298A},  // rigidbranch_v3 ps40_shadow, 0.5
    {.pixel_shader = 0x87CC721A},  // rigidwithdecalmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x87F1EEFE},  // rigidstandard gbuffer_unlit
    {.pixel_shader = 0x8A42A288},  // weightedwithdecaldirtblood ps40_gbuffer_skin
    {.pixel_shader = 0x8A83B40C},  // rigidstandard gbuffer_alpha_test
    {.pixel_shader = 0x8AC1EFE1},  // rigidstandardfire gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x8D4E1AC4},  // rigidwithdecaldirtmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x8EA3FE86},  // weighted ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0x90B2158B},  // rigidwithdecalbloodmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x9568EEA3},  // rigidwithdecalbloodmesh gbuffer_shroud
    {.pixel_shader = 0x982B2DC7},  // rigidambientmapmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0x9E3E9270},  // weightedwithdecalburn ps40_gbuffer
    {.pixel_shader = 0xA683585D},  // weighted ps40_gbuffer_skin_slm
    {.pixel_shader = 0xAC5DA7A8},  // rigidstandardblood gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xACB3D1D6},  // rigidstandardfire gbuffer_shroud
    {.pixel_shader = 0xB079E677},  // weightedwithblood ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0xB2FC4298},  // weightedwithdirtblood ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0xB371E099, .slot = 4},  // weighted4_ethereal_standard_alpha_blood ps_main_gbuffer, 0.5
    {.pixel_shader = 0xB7879B85, .slot = 1},  // weighted2_faction_colours_alpha ps_main_gbuffer, 0.5
    {.pixel_shader = 0xBA41FB0A},  // rigidanisotropic gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xBA42E779},  // rigidtileddirtmapmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xBA4DDCCD},  // rigidwithdecaldirtbloodmesh gbuffer_shroud
    {.pixel_shader = 0xBFE52EBB},  // weightedwithdecaldirt ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0xC0D2C2A4},  // weightedwithburn ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0xC4B63DC3},  // weightedwithdirtblood ps40_gbuffer_skin_slm
    {.pixel_shader = 0xC8839C24},  // rigidbranch_v3 ps40_gbuffer, 0.5
    {.pixel_shader = 0xC9EAC322},  // rigidwithdecaldirtbloodmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xCA75FCDD},  // rigidwithdirtbloodmesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xCBE16F4B},  // rigidtileddirtmapfiremesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xCE34ED72},  // weightedwithdirtblood ps40_gbuffer_skin
    {.pixel_shader = 0xD024CD86},  // weightedwithburn ps40_gbuffer_skin_slm
    {.pixel_shader = 0xD2D4C0B7},  // weightedwithdecalblood ps40_gbuffer_skin_slm
    {.pixel_shader = 0xD35521B1},  // weightedwithdirt ps40_gbuffer_skin
    {.pixel_shader = 0xD52D5F25},  // weightedwithblood ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0xD5B80DCF},  // weightedwithdecaldirtblood ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0xDA909BA4},  // weightedwithblood ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0xDCACA2A6},  // rigidtileddirtmapmesh gbuffer_shroud
    {.pixel_shader = 0xDCEEDB4B},  // weightedwithblood ps40_gbuffer_skin
    {.pixel_shader = 0xDF5CDFE5},  // weightedwithdecaldirt ps40_gbuffer
    {.pixel_shader = 0xDFF61C7B},  // rigidambientmapfiremesh gbuffer_alpha_test_shroud_fizzle_oblique_tris
    {.pixel_shader = 0xE25DD15B},  // weighted2_default_alpha_blood ps_directional_shadow, 0.5
    {.pixel_shader = 0xE37659BD},  // rigidambientmapfiremesh gbuffer_shroud
    {.pixel_shader = 0xE7751AA6},  // weightedwithdecaldirt ps40_gbuffer_skin_slm
    {.pixel_shader = 0xE9C50CEA},  // weightedwithdecaldirtblood ps40_gbuffer_skin_no_faction_colour
    {.pixel_shader = 0xE9E206A7},  // weightedwithburn ps40_gbuffer
    {.pixel_shader = 0xEAF2C95F},  // weightedwithburn ps40_gbuffer_skin
    {.pixel_shader = 0xEB7A5BCF},  // weighted ps40_gbuffer_skin
    {.pixel_shader = 0xF0AAE94A},  // weightedwithdirtblood ps40_gbuffer_skin_no_faction_colour_slm
    {.pixel_shader = 0xF2FA3E2E},  // weightedwithdirt ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0xF33D435F},  // weightedwithdirtburn ps40_gbuffer
    {.pixel_shader = 0xF4F35F7B},  // weighted ps40_shadow
    {.pixel_shader = 0xF809D456},  // weightedwithdecaldirtburn ps40_gbuffer_no_faction_colour
    {.pixel_shader = 0xFE0B0005},  // weightedwithdecal ps40_gbuffer_skin_no_faction_colour_slm
}};
static_assert(std::ranges::is_sorted(CUT_OUT_MASKS, {}, &twattila::rt_scene::PixelMask::pixel_shader));

}  // namespace twtroy::rt_cut_outs
