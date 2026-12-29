// dlaa_bridge.h's layout as numbers (R-2381 H1): the block's end in the 32- and 64-bit builds alike, the two sides' only contract.
// layout.py compiles it (no code) for both, then with each of its planted faults in the header, which must not compile.
#include <cstddef>

#include "dlaa_bridge.h"

using namespace twattila::dlaa_bridge;

static_assert(SharedBytes(39) == 964920);
static_assert(SharedBytes(40) == 964920);
static_assert(SharedBytes(41) == 964936);
static_assert(SharedBytes(42) == 964936);
static_assert(SharedBytes(43) == 964976);
static_assert(SharedBytes(45) == 964976);
static_assert(SharedBytes(46) == 964992);
static_assert(SharedBytes(65) == 965008);
static_assert(SharedBytes(66) == 965008);
static_assert(SharedBytes(67) == 965024 && offsetof(Shared, rt_sun_share) == 965008);
static_assert(SharedBytes(68) == 965040);
static_assert(SharedBytes(69) == 965064 && offsetof(Shared, fsr_masks) == 965040);
static_assert(SharedBytes(70) == 965064);
static_assert(SharedBytes(71) == 965080);
static_assert(offsetof(Shared, fg_haze) == 965064 && offsetof(Shared, fg_haze_written) == 965072);
static_assert(SharedBytes(72) == 965184);
static_assert(offsetof(Shared, rt_late_depth) == 965080 && offsetof(Shared, rt_late_unproject) == 965112 && offsetof(Shared, rt_late_layer) == 965176);
static_assert(SharedBytes(73) == 1100384);
static_assert(offsetof(Shared, rt_bodies_texture) == 965184 && offsetof(Shared, rt_placement_bodies) == 965212);
static_assert(SharedBytes(74) == 1170016);
static_assert(offsetof(Shared, rt_capture_cutoffs) == 1100384 && offsetof(Shared, rt_compact_cutoffs) == 1104480);
static_assert(SharedBytes(75) == 1170064);
static_assert(SharedBytes(76) == 1170072 && offsetof(Shared, specular_f0) == 1170064);
static_assert(SharedBytes(77) == 1178312);
static_assert(offsetof(Shared, rt_room) == 1178360);
static_assert(SharedBytes(84) == 1182512 && offsetof(Shared, rt_refused) == 1178416 && sizeof(RtRefused) == 16);
static_assert(SharedBytes(85) == 1182512);
static_assert(offsetof(Shared, rt_vertex_values) == 1170072 && offsetof(Shared, rt_capture_surfaces) == 1170120);
static_assert(SharedBytes(78) == 1178312);
static_assert(SharedBytes(86) == 1182744);
static_assert(offsetof(Shared, rt_ground_sums) == 1182512 && offsetof(Shared, rt_ground_maps) == 1182680 && offsetof(Shared, rt_ground_held) == 1182736);
static_assert(SharedBytes(87) == 1182776 && offsetof(Shared, rt_volume_all) == 1182744 && offsetof(Shared, rt_volume_torches) == 1182760);
static_assert(SharedBytes(88) == 1182776);
static_assert(SharedBytes(89) == 1182784 && offsetof(Shared, rt_volume_sun_frame) == 1182776 && offsetof(Shared, rt_smoke_brightness) == 1182780);
static_assert(SharedBytes(RT_FOG_MARCH_VERSION - 1) == 1182784 && SharedBytes(RT_FOG_MARCH_VERSION) == 1183824);
static_assert(offsetof(Shared, rt_fog_march) == 1182784 && offsetof(Shared, rt_air_lights) == 1182792 && offsetof(Shared, rt_air_light_count) == 1183816);
static_assert(SharedBytes(RT_BOUNCE_STRENGTH_VERSION) == 1183832 && offsetof(Shared, rt_bounce_strength) == 1183824);
static_assert(SharedBytes(94) == 1183848 && offsetof(Shared, rt_moving_values) == 1183840);
static_assert(SharedBytes(95) == 1183848);
static_assert(SharedBytes(96) == 1183944 && offsetof(Shared, rr_last_camera) == 1183848 && offsetof(Shared, rr_last_guides) == 1183936);
static_assert(SharedBytes(FG_HUD_ALPHA_VERSION - 1) == 1183944 && SharedBytes(FG_HUD_ALPHA_VERSION) == 1183960);
static_assert(offsetof(Shared, fg_hud_alpha) == 1183944 && offsetof(Shared, fg_hud_alpha_written) == 1183952);
static_assert(SharedBytes(ADDED_CORNERS_VERSION - 1) == 1183960 && SharedBytes(ADDED_CORNERS_VERSION) == 1200352);
static_assert(offsetof(Shared, rt_added_count) == 1183960 && offsetof(Shared, rt_added_corners) == 1183968 && sizeof(RtAddedCorners) == 16);
static_assert(SharedBytes(RT_LATE_BOUNCE_VERSION - 1) == 1200360 && SharedBytes(RT_LATE_BOUNCE_VERSION) == 1200392);
static_assert(offsetof(Shared, rt_late_material) == 1200360 && offsetof(Shared, rt_late_bounced) == 1200384);
static_assert(SharedBytes(112) == 1200392);
static_assert(SharedBytes(RT_LATE_REFLECTION_VERSION) == 1200408 && offsetof(Shared, rt_late_reflection) == 1200392 && offsetof(Shared, rt_late_reflected) == 1200400);
static_assert(SharedBytes(RT_TORCH_PARTS_VERSION) == 1200424);
static_assert(SharedBytes(RT_LATE_TORCHES_VERSION) == 1200424 && offsetof(Shared, rt_late_torches) == 1200408 && offsetof(Shared, rt_late_torched) == 1200416);
static_assert(offsetof(Shared, rt_volume_light) == 1170016 && offsetof(Shared, rt_volume_quality) == 1170048 && offsetof(Shared, rt_volume_frame) == 1170056);
static_assert(SharedBytes(79) == 1178320 && offsetof(Shared, rt_water_lobe) == 1178312);
static_assert(SharedBytes(81) == 1178328 && offsetof(Shared, rr_diffuse_albedo) == 1178320);
static_assert(SharedBytes(82) == 1178336 && offsetof(Shared, set_exchange) == 1178328);
static_assert(SharedBytes(83) == 1178360 && offsetof(Shared, rt_places) == 1178336);
static_assert(offsetof(Shared, rt_places_now) == 1178352);
static_assert(offsetof(Shared, rt_light_total) == 964976 && offsetof(Shared, rt_light_fill) == 964988);
static_assert(offsetof(Shared, rt_smoke_map) == 965024 && offsetof(Shared, rt_smoke_views) == 965032);
static_assert(offsetof(Shared, rt_eye) == 964936 && sizeof(Shared::rt_eye) == 16);
static_assert(offsetof(Shared, rt_jitter) == 964952 && sizeof(Shared::rt_jitter) == 16);
static_assert(offsetof(Shared, rt_geo_normal) == 964968 && sizeof(Shared::rt_geo_normal) == 8);
static_assert(RT_SCENE_MOTION_DEPTH == 16384 && RT_SCENE_RESET == 32768);
static_assert(SharedBytes(SMOOTH_EDGES_VERSION - 1) == 1200352 && SharedBytes(SMOOTH_EDGES_VERSION) == 1200360 && offsetof(Shared, rt_smooth_edges) == 1200352);
static_assert(SharedBytes(RT_PIECES_VERSION - 1) == 1200424 && SharedBytes(RT_PIECES_VERSION) == 1270624 && offsetof(Shared, rt_pieces) == 1200424);
static_assert(SharedBytes(RT_SEE_THROUGH_VERSION - 1) == 1270624 && SharedBytes(RT_SEE_THROUGH_VERSION) == 1270656 && offsetof(Shared, rt_see_through) == 1270624
              && offsetof(Shared, rt_see_through_layers) == 1270648);
static_assert(SharedBytes(RT_LAYERS_VERSION - 1) == 1270656 && SharedBytes(RT_LAYERS_VERSION) == 1287072 && offsetof(Shared, rt_layer_corners) == 1270656
              && offsetof(Shared, rt_layer_draws) == 1270688 && sizeof(RtLayerDraw) == 16);
static_assert(offsetof(Shared, rt_rows_buffer) == 1200920 && offsetof(Shared, rt_piece_test) == 1200952 && offsetof(Shared, rt_piece_answer) == 1200988);
static_assert(offsetof(Shared, rt_compact_rows) == 1200992 && offsetof(Shared, rt_capture_rows) == 1266528 && sizeof(RtPiece) == 16);
