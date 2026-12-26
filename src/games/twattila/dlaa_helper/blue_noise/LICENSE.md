The blue noise of the rays NVIDIA's NRD denoises (SIGMA's sun, REBLUR's ambient and specular occlusion; R-1819 #5, R-2840):
sobol_128x128x12.bin, 393,216 bytes, sha256 d99987d2855bf31a7ba1d7e63c5492e170e34c359c735b4531bb4021daf20012.

It is made of the numbers of two table files of AMD FidelityFX SSSR: samplerBlueNoiseErrorDistribution_128x128_OptimizedFor_2d2d2d2d_4spp.cpp
(FidelityFX SDK 1.1.4) and ..._8spp.cpp (github.com/GPUOpen-Effects/FidelityFX-SSSR, sample/libs/samplerCPP). They hold the ranking
and scrambling tables of Heitz, Belcour, Ostromoukhov, Coeurjolly, Iehl 2019, "A Low-Discrepancy Sampler that Distributes Monte
Carlo Errors as a Blue Noise in Screen Space". NVIDIA's NRD-Sample reads tables of the same authors in the same way; its own files
come without a licence and are not used.

Slices of 128 x 128 texels, two bytes a texel; in the file: slice, y, x, (first number, second number).
Slices 0 to 3: the table made for 4 samples, sample 0 to 3 (the sun, 4 frames a cycle).
Slices 4 to 11: the table made for 8 samples, sample 0 to 7 (the occlusions, 8 frames a cycle).
For sample s, pixel (x, y), number d (0 or 1), at = (x + y * 128) * 8 + d of its own table:
  value = sobol_256spp_256d[(s ^ rankingTile[at]) * 256 + d] ^ scramblingTile[at]
(rankingTile holds the same key for both numbers.) build.ps1 puts the bytes into rt_blue_noise.h in the build folder; the helper
uploads them once, with the masks below behind them, as one R8G8 128 x 128 x 44 array (rt_scene.hlsli sun_blue_noise).

Credit: Heitz et al. 2019 (the tables), AMD FidelityFX SDK and FidelityFX SSSR (the files). AMD's licence, one text for both files:

Copyright (C) 2024 Advanced Micro Devices, Inc. (the 4-sample file, "part of the FidelityFX SDK")
Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved. (the 8-sample file, FidelityFX SSSR)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

The noise that says which rays meet a thing the game fades (rt_scene.hlsli FadeNumber; R-2386):
stbn_128x128x64.bin, 1,048,576 bytes, sha256 1a57faf16d4f290bfe8eec5ccf75298faebdc09da7cbe23ca0dd1b2930a9d748.
The 64 masks of NVIDIA RTX Remix's src/util/util_blueNoise_128x128x64.h (github.com/NVIDIAGameWorks/dxvk-remix, commit a437ee8), byte for byte
those of NVIDIA Falcor's data/bluenoise/2Dx1D/bn_2Dx1D_128x128x64_0..63.png; in the file: slice (0 to 31), y, x, (mask slice, mask slice + 32).
RTX Remix's licence:

Copyright (c) 2021, NVIDIA CORPORATION. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and associated documentation files (the "Software"),
to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense,
and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
DEALINGS IN THE SOFTWARE.
