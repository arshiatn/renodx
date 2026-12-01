// Exposure Meter Fix (Experimental, off): our compute_luma_stats (shaders/autoexposure00, 0x96BCFCBB) with a barrier after
// the game's set of g_luma_stats, so its sum is the true one, the same every run. The add-on binds it in that shader's place
// while the row is on (twwarhammer2/modded_auto_exposure.hpp BindMeterFix); off, that shader stays our recompile of
// the game's (R-642).
#define AUTO_EXPOSURE_METER_FIX
#include "shaders/autoexposure00_0x96BCFCBB.cs_5_0.hlsl"
