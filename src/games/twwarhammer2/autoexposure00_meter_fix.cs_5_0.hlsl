// Exposure Meter Fix (Experimental, off; Warhammer's): our compute_luma_stats (shaders/autoexposure00, 0xA50883CE) with a
// barrier after the game's set of g_luma_stats, so its sum is the true one, the same every run. The add-on binds it in that
// shader's place while the row is on (modded_auto_exposure.hpp BindMeterFix); off, that shader stays our recompile
// of the game's (R-642).
#define AUTO_EXPOSURE_METER_FIX
#include "shaders/autoexposure00_0xA50883CE.cs_5_0.hlsl"
