// Tests alone: which samples light a texel, NVIDIA's own text (Mara, McGuire, Nowrouzezahrai and Luebke 2016, "Deep G-Buffers for Stable
// Global Illumination Approximation", DeepGBufferRadiosity.pix:250-277 as the G3D Innovation Engine ships it, BSD license, Copyright (c)
// NVIDIA) in HLSL, with USE_TAP_NORMAL (her best quality's). Changed: GLSL's type names; `visibilityWeight_Y`, which hers never writes, is 0;
// `radius` is the pass's. The pass takes weight_Y alone: how much a sample brings is the visibility bitmask's.

#define USE_TAP_NORMAL 1

typedef float3 Point3;
typedef float3 Vector3;
typedef float3 Radiosity3;
typedef float3 Irradiance3;

static const float radius2 = LB.radius * LB.radius;

void iiValueFromPositionsAndNormalsAndLambertian(int2 ssP, Point3 X, Vector3 n_X, Point3 Y, Vector3 n_Y, Radiosity3 radiosity_Y, out Irradiance3 E, out float weight_Y, out float visibilityWeight_Y) {

    visibilityWeight_Y = 0.0;
    Vector3 YminusX = Y - X;
    Vector3 w_i = normalize(YminusX);
    weight_Y = ((dot(w_i, n_X) > 0.0)
#   if USE_TAP_NORMAL
        && (dot(-w_i, n_Y) > 0.01)
#   endif
        ) ? 1.0 : 0.0; // Backface check

    // E = radiosity_Y * dot(w_i, n_X) * weight_Y * float(dot(YminusX, YminusX) < radius2);

    if ((dot(YminusX, YminusX) < radius2) && // Radius check
        (weight_Y > 0)) {
        E = radiosity_Y * dot(w_i, n_X);
    } else {
#       if USE_TAP_NORMAL == 0
            weight_Y = 0;
#       endif
        E = (float3)0;
    }
}
