#ifndef SRC_GAMES_TWATTILA_EXPOSURE_HISTOGRAM_HLSLI_
#define SRC_GAMES_TWATTILA_EXPOSURE_HISTOGRAM_HLSLI_

// [NV: Donut ToneMappingPasses.h:90 256 bins; histogram_cs.hlsl the fixed point.]
#define HISTOGRAM_BINS 256
#define HISTOGRAM_ONE 64
// The range of light: -5 to 10 EV100, light 2^-8 to 2^7 [NV: nvpro_core2 nvshaders/tonemap_io.h.slang:99-100 evMinValue,
// evMaxValue; tonemap_functions.h.slang:59 EV100 = log2(8 x light)]. Donut's own 2^-10 to 2^4 is marked "TODO: figure out how
// to set these properly" (ToneMappingPasses.cpp:280-281) and ends below Attila's metering (3 to 50).
#define HISTOGRAM_MIN_LOG2 (-8.f)
#define HISTOGRAM_STOPS 15.f

#endif  // SRC_GAMES_TWATTILA_EXPOSURE_HISTOGRAM_HLSLI_
