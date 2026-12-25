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
static_assert(offsetof(Shared, rt_vertex_values) == 1170072 && offsetof(Shared, rt_capture_surfaces) == 1170120);
static_assert(SharedBytes(78) == 1178312);
static_assert(offsetof(Shared, rt_volume_light) == 1170016 && offsetof(Shared, rt_volume_quality) == 1170048 && offsetof(Shared, rt_volume_frame) == 1170056);
static_assert(SharedBytes(79) == 1178320 && offsetof(Shared, rt_water_lobe) == 1178312);
static_assert(SharedBytes(80) == 1248520 && offsetof(Shared, rt_pieces) == 1178320 && offsetof(Shared, rt_rows_buffer) == 1178816);
static_assert(offsetof(Shared, rt_piece_test) == 1178848 && offsetof(Shared, rt_piece_answer) == 1178884);
static_assert(offsetof(Shared, rt_compact_rows) == 1178888 && offsetof(Shared, rt_capture_rows) == 1244424 && sizeof(RtPiece) == 16);
static_assert(offsetof(Shared, rt_light_total) == 964976 && offsetof(Shared, rt_light_fill) == 964988);
static_assert(offsetof(Shared, rt_smoke_map) == 965024 && offsetof(Shared, rt_smoke_views) == 965032);
static_assert(offsetof(Shared, rt_eye) == 964936 && sizeof(Shared::rt_eye) == 16);
static_assert(offsetof(Shared, rt_jitter) == 964952 && sizeof(Shared::rt_jitter) == 16);
static_assert(offsetof(Shared, rt_geo_normal) == 964968 && sizeof(Shared::rt_geo_normal) == 8);
static_assert(RT_SCENE_MOTION_DEPTH == 16384 && RT_SCENE_RESET == 32768);
