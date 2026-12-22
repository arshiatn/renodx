// A battle frame's constants (Attila 64, day, captured 12-04, its deferred sun draw): the camera, shadow map and lighting
// buffers every G1 reader shares by name and layout, each variable's 32-bit words.
#pragma once
#include <array>
#include <cstdint>
#include <span>

struct CapturedConstant {
  const char* buffer;
  const char* variable;
  std::span<const uint32_t> words;
};

constexpr std::array<uint32_t, 3> CAMERA_POSITION = {0xC45C2E40, 0x40B1B95D, 0x43DD3889};
constexpr std::array<uint32_t, 16> VIEW = {
    0xBDEB66D4, 0x316B66D5, 0x3F7E4DA3, 0xC4072F74, 0xBEBBE0AE, 0x3F6DE4C1, 0xBD2DE9CE, 0xC39AC711,
    0xBF6C511E, 0xBEBD2196, 0xBDDAC08D, 0xC43EEC91, 0x00000000, 0x00000000, 0x00000000, 0x3F800000,
};
constexpr std::array<uint32_t, 16> PROJECTION = {
    0x3F6208E2, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3FC8EB74, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x3F800285, 0xBF800285, 0x00000000, 0x00000000, 0x3F800000, 0x00000000,
};
constexpr std::array<uint32_t, 16> VIEW_PROJECTION = {
    0xBDCFD8F2, 0x314FD8F3, 0x3F60895D, 0xC3EEB92A, 0xBF137454, 0x3FBAB584, 0xBD887E9D, 0xC3F2F3C0,
    0xBF6C55C5, 0xBEBD254F, 0xBDDAC4DB, 0xC43F3054, 0xBF6C511E, 0xBEBD2196, 0xBDDAC08D, 0xC43EEC91,
};
constexpr std::array<uint32_t, 16> INV_VIEW = {
    0xBDEB66D6, 0xBEBBE0AE, 0xBF6C511D, 0xC45C2E41, 0x31800000, 0x3F6DE4C1, 0xBEBD2195, 0x40B1B940,
    0x3F7E4DA5, 0xBD2DE9CE, 0xBDDAC08B, 0x43DD3889, 0x80000000, 0x00000000, 0x80000000, 0x3F800000,
};
constexpr std::array<uint32_t, 16> INV_PROJECTION = {
    0x3F90F809, 0x80000000, 0x00000000, 0x80000000, 0x80000000, 0x3F23170A, 0x80000000, 0x00000000,
    0x00000000, 0x80000000, 0x00000000, 0x3F7FFFFF, 0x80000000, 0x00000000, 0xBF7FFAF5, 0x3F7FFFFF,
};
constexpr std::array<uint32_t, 16> INV_VIEW_PROJECTION = {
    0xBE05521B, 0xBE6F6763, 0x445C31C5, 0xC45C712F, 0xB4FDFE3E, 0x3F179339, 0xC0B1BC4F, 0x40A5ED77,
    0x3F900569, 0xBCDD9CD4, 0xC3DD3C12, 0x43DD32C1, 0x80000000, 0x00000000, 0xBF80020C, 0x3F800491,
};
constexpr std::array<uint32_t, 4> CAMERA_NEAR_FAR = {0x3F800000, 0x464B2000, 0x38A154F1, 0x38A154F1};
constexpr std::array<uint32_t, 1> TIME_IN_SEC = {0x442F26A8};
constexpr std::array<uint32_t, 2> G_INVERSE_FOCAL_LENGTH = {0x3F90F809, 0x3F23170A};
constexpr std::array<uint32_t, 1> G_VERTICAL_FOV = {0x3F91361E};
constexpr std::array<uint32_t, 4> G_SCREEN_SIZE = {0x45700000, 0x45070000, 0x39888889, 0x39F2B9D6};
constexpr std::array<uint32_t, 1> G_VPOS_TEXEL_OFFSET = {0x00000000};
constexpr std::array<uint32_t, 4> G_VIEWPORT_DIMENSIONS = {0x45700000, 0x45070000, 0x39888889, 0x39F2B9D6};
constexpr std::array<uint32_t, 4> G_RENDER_TARGET_DIMENSIONS = {0x45700000, 0x45070000, 0x39888889, 0x39F2B9D6};
constexpr std::array<uint32_t, 4> G_CAMERA_TEMP0 = {0x00000000, 0x00000000, 0x00000000, 0x00000000};
constexpr std::array<uint32_t, 4> G_CAMERA_TEMP1 = {0x00000000, 0x00000000, 0x00000000, 0x00000000};
constexpr std::array<uint32_t, 4> G_CAMERA_TEMP2 = {0x00000000, 0x00000000, 0x00000000, 0x00000000};
constexpr std::array<uint32_t, 4> G_CLIP_RECT = {0xBF800000, 0xBF800000, 0x3F800000, 0x3F800000};
constexpr std::array<uint32_t, 1> G_NUM_OF_SAMPLES = {0x00000001};
constexpr std::array<uint32_t, 4> G_VHARDSHADOWBUFFERSIZE = {0x45000000, 0x45000000, 0x3A000000, 0x3A000000};
constexpr std::array<uint32_t, 4> G_VSOFTSHADOWBUFFERSIZE = {0x3F800000, 0x3F800000, 0x3F800000, 0x3F800000};
constexpr std::array<uint32_t, 64> G_AMHARDSPLIT = {
    0xBE6D9D61, 0x3EAC9B30, 0xBE42576A, 0xC2DE15DE, 0x3D70C8B8, 0x3B9B6942, 0x3E1DBF28, 0xC10285EC,
    0xBE8F9F20, 0xBD7DF345, 0xBEDA5605, 0xC1EB6288, 0xBEB676DC, 0xBCEB89E0, 0xBF6F1417, 0x43105B41,
    0xBF04B440, 0x3F15582F, 0xBF1F9D4C, 0x42465438, 0x3E154ABC, 0x3C40B79D, 0x3EC39D13, 0x421CBC76,
    0xBF486F90, 0xBE977940, 0xBE68F786, 0xC3DF6715, 0xBEB676DB, 0xBCEB89E8, 0xBF6F1415, 0x43CD5D82,
    0xBEC2D31E, 0x3F31E845, 0xBE139B2E, 0xC1F19C10, 0xBB288A00, 0xB9599200, 0xBBDCD580, 0x443C616B,
    0xBF9E335A, 0xBF01B5AD, 0xBD453E90, 0xC44C4D45, 0xBEB676DA, 0xBCEB89DB, 0xBF6F1417, 0x4486D2AF,
    0xBF14F49E, 0x3F3C830D, 0xBF1A9E69, 0x44C97882, 0x3C6A7280, 0x3A9751A0, 0x3D199880, 0x44EFA6AC,
    0xBFC66671, 0xBF272115, 0x3D9C0944, 0xC4865060, 0xBEB676DA, 0xBCEB89E1, 0xBF6F1417, 0x4521421A,
};
constexpr std::array<uint32_t, 64> G_AMSOFTSPLIT = {
    0x3F800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3F800000,
    0x3F800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3F800000,
    0x3F800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3F800000,
    0x3F800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x3F800000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3F800000,
};
constexpr std::array<uint32_t, 2> G_FFADERANGE = {0x3DCCCCCD, 0x3E90AF84};
constexpr std::array<uint32_t, 1> G_SAMPLE_BIAS = {0x00000000};
constexpr std::array<uint32_t, 1> G_ISPLITCOUNT = {0x40800000};
constexpr std::array<uint32_t, 3> G_SHADOW_LIGHT_DIRECTION = {0xBF5A7289, 0xBECB55A3, 0x3EACFAD7};
constexpr std::array<uint32_t, 17> G_SPLIT_DISTANCES = {
    0x3F800000, 0x00000000, 0x00000000, 0x00000000, 0x420200F7, 0x00000000, 0x00000000, 0x00000000,
    0x42FE01EE, 0x00000000, 0x00000000, 0x00000000, 0x43ADC154, 0x00000000, 0x00000000, 0x00000000,
    0x444D0192,
};
constexpr std::array<uint32_t, 16> G_SPLIT_UV_TEXTURE_BOUNDS = {
    0x00000000, 0x00000000, 0x3F000000, 0x3F000000, 0x3F000000, 0x00000000, 0x3F800000, 0x3F000000,
    0x00000000, 0x3F000000, 0x3F000000, 0x3F800000, 0x3F000000, 0x3F000000, 0x3F800000, 0x3F800000,
};
constexpr std::array<uint32_t, 1> G_APPLY_ENVIRONMENT_SPECULAR = {0x00000000};
constexpr std::array<uint32_t, 3> SUN_DIRECTION = {0xBF5A724E, 0xBECB56F5, 0x3EACFA70};
constexpr std::array<uint32_t, 3> SUN_COLOUR = {0x46435000, 0x45E76BC0, 0x45866288};
constexpr std::array<uint32_t, 7> AMBIENT_CUBE_LR = {0x4004A558, 0x402EB21F, 0x4079C830, 0x00000000, 0x3F372CAF, 0x3FC1A481, 0x4058B81F};
constexpr std::array<uint32_t, 7> AMBIENT_CUBE_TB = {0x3FE3EEAF, 0x404C3555, 0x40CC0C3B, 0x00000000, 0x3FD26815, 0x3FFFA9B3, 0x404019BE};
constexpr std::array<uint32_t, 7> AMBIENT_CUBE_FB = {0x401E2FE7, 0x404C3555, 0x40926DF0, 0x00000000, 0x3F4DAA83, 0x3FC1A481, 0x4058B81F};
constexpr std::array<uint32_t, 3> G_DEEP_WATER_COLOUR = {0x3A9D8404, 0x3C2A5B64, 0x3CB454D3};
constexpr std::array<uint32_t, 3> G_SHALLOW_WATER_COLOUR = {0x3D955F18, 0x3D18314E, 0x3BCAB3F9};
constexpr std::array<uint32_t, 3> G_SEA_BED_LIGHT_SCATTER = {0x3F68F5C3, 0x3F666667, 0x3F5EB852};
constexpr std::array<uint32_t, 1> G_REFRACTION_LIGHT_SCATTER = {0x3ECCCCCD};
constexpr std::array<uint32_t, 1> G_HDR_ON = {0x3F800000};
constexpr std::array<uint32_t, 1> G_SSR_ENABLED = {0x00000001};
constexpr std::array<CapturedConstant, 42> CAPTURED_CONSTANTS = {{
    {"camera_VS_PS", "camera_position", CAMERA_POSITION},
    {"camera_VS_PS", "view", VIEW},
    {"camera_VS_PS", "projection", PROJECTION},
    {"camera_VS_PS", "view_projection", VIEW_PROJECTION},
    {"camera_VS_PS", "inv_view", INV_VIEW},
    {"camera_VS_PS", "inv_projection", INV_PROJECTION},
    {"camera_VS_PS", "inv_view_projection", INV_VIEW_PROJECTION},
    {"camera_VS_PS", "camera_near_far", CAMERA_NEAR_FAR},
    {"camera_VS_PS", "time_in_sec", TIME_IN_SEC},
    {"camera_VS_PS", "g_inverse_focal_length", G_INVERSE_FOCAL_LENGTH},
    {"camera_VS_PS", "g_vertical_fov", G_VERTICAL_FOV},
    {"camera_VS_PS", "g_screen_size", G_SCREEN_SIZE},
    {"camera_VS_PS", "g_vpos_texel_offset", G_VPOS_TEXEL_OFFSET},
    {"camera_VS_PS", "g_viewport_dimensions", G_VIEWPORT_DIMENSIONS},
    {"camera_VS_PS", "g_render_target_dimensions", G_RENDER_TARGET_DIMENSIONS},
    {"camera_VS_PS", "g_camera_temp0", G_CAMERA_TEMP0},
    {"camera_VS_PS", "g_camera_temp1", G_CAMERA_TEMP1},
    {"camera_VS_PS", "g_camera_temp2", G_CAMERA_TEMP2},
    {"camera_VS_PS", "g_clip_rect", G_CLIP_RECT},
    {"camera_VS_PS", "g_num_of_samples", G_NUM_OF_SAMPLES},
    {"shadowmap_PS", "g_vHardShadowBufferSize", G_VHARDSHADOWBUFFERSIZE},
    {"shadowmap_PS", "g_vSoftShadowBufferSize", G_VSOFTSHADOWBUFFERSIZE},
    {"shadowmap_PS", "g_amHardSplit", G_AMHARDSPLIT},
    {"shadowmap_PS", "g_amSoftSplit", G_AMSOFTSPLIT},
    {"shadowmap_PS", "g_fFadeRange", G_FFADERANGE},
    {"shadowmap_PS", "g_sample_bias", G_SAMPLE_BIAS},
    {"shadowmap_PS", "g_iSplitCount", G_ISPLITCOUNT},
    {"shadowmap_PS", "g_shadow_light_direction", G_SHADOW_LIGHT_DIRECTION},
    {"shadowmap_PS", "g_split_distances", G_SPLIT_DISTANCES},
    {"shadowmap_PS", "g_split_uv_texture_bounds", G_SPLIT_UV_TEXTURE_BOUNDS},
    {"lighting_VS_PS", "g_apply_environment_specular", G_APPLY_ENVIRONMENT_SPECULAR},
    {"lighting_VS_PS", "sun_direction", SUN_DIRECTION},
    {"lighting_VS_PS", "sun_colour", SUN_COLOUR},
    {"lighting_VS_PS", "ambient_cube_lr", AMBIENT_CUBE_LR},
    {"lighting_VS_PS", "ambient_cube_tb", AMBIENT_CUBE_TB},
    {"lighting_VS_PS", "ambient_cube_fb", AMBIENT_CUBE_FB},
    {"lighting_VS_PS", "g_deep_water_colour", G_DEEP_WATER_COLOUR},
    {"lighting_VS_PS", "g_shallow_water_colour", G_SHALLOW_WATER_COLOUR},
    {"lighting_VS_PS", "g_sea_bed_light_scatter", G_SEA_BED_LIGHT_SCATTER},
    {"lighting_VS_PS", "g_refraction_light_scatter", G_REFRACTION_LIGHT_SCATTER},
    {"lighting_VS_PS", "g_hdr_on", G_HDR_ON},
    {"lighting_VS_PS", "g_ssr_enabled", G_SSR_ENABLED},
}};
