// Exposure Meter Fix (on by default; Warhammer's too): our compute_luma_stats (shaders/autoexposure00, 0xA50883CE) with a
// barrier after the game's set of g_luma_stats, so its sum is the true one, the same every run. The add-on binds it in the
// game's place while the row is on (modded_auto_exposure.hpp LumaStatsCode); with both rows off the game's own bytes run
// (R-642).
#include "shaders/autoexposure00_0xA50883CE.cs_5_0.hlsl"
