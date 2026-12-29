// This file is part of the FidelityFX SDK.
//
// Copyright (C) 2026 Advanced Micro Devices, Inc.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

// Changed for RenoDX's test/tw_rrg_pack (tests.cpp): the lines of the denoiser sample's PathTracing.cs.hlsl that write the
// denoiser's inputs (Samples/Denoisers/FidelityFX_Denoiser/dx12/shaders, SDK 2.4.0, :388-402, :421-447, :506-544), the
// traced values read from textures in place of the sample's rays, and the random number of its dither too (g_roll: tests.cpp's, the
// one our pass draws); everything else as AMD wrote it. UnitVector.hlsli comes whole from the kit, not a copy (run.ps1 checks its files' sha256).
// AMD_PACK: AMD's own packing on the registers of rt_rrg_pack.hlsl; AMD_SUN: u5 / u6 are the dominant light's distance and
// the ambient occlusion, else the indirect light and the specular occlusion.
// AMD_DECODE: AMD's own reading of a packed set (DenoisingCompose.cs.hlsl: Square and DecodeUnitVector_Octahedron).
#include "UnitVector.hlsli"  // with Numeric.hlsli and Types.h

#if defined(AMD_PACK)
Texture2D<float4> g_position : register(t1);        // w 0: the ray met nothing
Texture2D<float4> g_normal : register(t40);         // unit length after normalize
Texture2D<float> g_roughness : register(t41);       // perceptualRoughness
Texture2D<float4> g_diffuse : register(t42);        // baseColor * (1 - metalness)
Texture2D<float4> g_specularFactor : register(t43); // reflectance0 * brdf.x + brdf.y
Texture2D<float4> g_traced : register(t45);         // radiance, hit distance; AMD_SUN: y the hit distance
Texture2D<float> g_open : register(t46);            // the occlusion
Texture2D<float> g_roll : register(t49);            // rngSampler's number

RWTexture2D<unorm float4> g_normals : register(u2);
RWTexture2D<unorm float4> g_specularAlbedo : register(u3);
RWTexture2D<unorm float4> g_diffuseAlbedo : register(u4);
#if defined(AMD_SUN)
RWTexture2D<float> g_dominantLightHitDistance : register(u5);
#else
RWTexture2D<float4> g_indirectSpecular : register(u5);
#endif
RWTexture2D<unorm float> g_specularOcclusion : register(u6);

namespace rr
{
    void Pack(U32x2 pixel)
    {
        F32x4 indirectSpecular         = F32x4(0.0f, 0.0f, 0.0f, g_fp16_max);
        F32   dominantLightHitDistance = 0.0f;
        F32   specularOcclusion        = 1.0f;
        F32x3 diffuseAlbedo            = 0.0f;
        F32x3 specularAlbedo           = 0.0f;
        F32x4 normalRoughnessMaterial  = 0.0f;

        if (0.0f < g_position[pixel].w)
        {
            const F32x3 nWorld         = normalize(g_normal[pixel].xyz);
            const F32   roughness      = saturate(g_roughness[pixel]);
            const F32   dither         = lerp(-1.0f, 1.0f, g_roll[pixel]) / 1024.0f;
            const F32x3 specularFactor = g_specularFactor[pixel].rgb;

            // sqrt encoding
            diffuseAlbedo   = sqrt(g_diffuse[pixel].rgb);
            specularAlbedo  = sqrt(saturate(abs(specularFactor + dither)));
            // octahedron encoding
            normalRoughnessMaterial = F32x4(EncodeUnitVector_Octahedron(nWorld), roughness, 0.0f);

            indirectSpecular         = g_traced[pixel];
            dominantLightHitDistance = g_traced[pixel].y;
            specularOcclusion        = saturate(g_open[pixel]);
        }

        g_diffuseAlbedo[pixel]  = F32x4(diffuseAlbedo, 0.0f);
        g_specularAlbedo[pixel] = F32x4(specularAlbedo, 0.0f);
        g_normals[pixel]        = normalRoughnessMaterial;
#if defined(AMD_SUN)
        g_dominantLightHitDistance[pixel] = dominantLightHitDistance;
#else
        g_indirectSpecular[pixel]         = indirectSpecular;
#endif
        g_specularOcclusion[pixel]        = specularOcclusion;
    }
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    rr::Pack(id.xy);
}
#elif defined(AMD_DECODE)
Texture2D<float4> g_normals : register(t40);
Texture2D<float4> g_specularAlbedo : register(t41);
Texture2D<float4> g_diffuseAlbedo : register(t42);
RWTexture2D<float4> g_decodedNormal : register(u0);    // w: the roughness
RWTexture2D<float4> g_decodedSpecular : register(u1);  // w: the material type
RWTexture2D<float4> g_decodedDiffuse : register(u2);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const float4 packed = g_normals[id.xy];
    g_decodedNormal[id.xy]   = float4(rr::DecodeUnitVector_Octahedron(packed.xy), packed.z);
    g_decodedSpecular[id.xy] = float4(rr::Square(g_specularAlbedo[id.xy].rgb), packed.w * 3.0f);
    g_decodedDiffuse[id.xy]  = float4(rr::Square(g_diffuseAlbedo[id.xy].rgb), 0.0f);
}
#endif
