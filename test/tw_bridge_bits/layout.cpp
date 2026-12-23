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
static_assert(SharedBytes(69) == 965008);
static_assert(SharedBytes(70) == 1034640);
static_assert(SharedBytes(71) == 1042880);
static_assert(offsetof(Shared, rt_vertex_values) == 1034640 && offsetof(Shared, rt_capture_surfaces) == 1034688);
static_assert(offsetof(Shared, rt_capture_cutoffs) == 965008 && offsetof(Shared, rt_compact_cutoffs) == 969104);
static_assert(offsetof(Shared, rt_light_total) == 964976 && offsetof(Shared, rt_light_fill) == 964988);
static_assert(offsetof(Shared, rt_eye) == 964936 && sizeof(Shared::rt_eye) == 16);
static_assert(offsetof(Shared, rt_jitter) == 964952 && sizeof(Shared::rt_jitter) == 16);
static_assert(offsetof(Shared, rt_geo_normal) == 964968 && sizeof(Shared::rt_geo_normal) == 8);
static_assert(RT_SCENE_MOTION_DEPTH == 16384 && RT_SCENE_RESET == 32768);
