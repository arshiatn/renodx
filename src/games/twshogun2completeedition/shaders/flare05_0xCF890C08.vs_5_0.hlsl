// The sun's flares below 100% (twattila/lensflare_vertex.hlsli).
#include "../shared.h"
#define LENS_FLARE            1
#define LENS_FLARE_VIEW       2
#define LENS_FLARE_PROJECTION 6
#define LENS_FLARE_SHARE      (SI.sun_seen_share > 0.f ? SI.sun_seen_share : 1.f)
#include "../../twattila/lensflare_vertex.hlsli"
