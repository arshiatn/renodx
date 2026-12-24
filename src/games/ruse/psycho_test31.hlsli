#if (__SHADER_TARGET_MAJOR == 3)
// SM3: fxc lowers isinf() to rcp(x) == 0 and then miscompiles V31 (the whole
// tonemapper folds to black). SM3 has no reliable NaN/Inf anyway: checks off.
#define isnan(x) ((x) != (x))
#define isinf(x) ((x) != (x))
#endif

#include "../twattila/psycho_test31.hlsli"

#if (__SHADER_TARGET_MAJOR == 3)
#undef isnan
#undef isinf
#endif
