SIGMA's sun-disk blue noise (R-1819 #5): the 128 PNGs here are unchanged copies of NVIDIA Falcor's data/bluenoise/2Dx1D
spatio-temporal blue-noise masks (github.com/NVIDIAGameWorks/Falcor, commit 759aad033ff610fb0d82c74f7e0a508d0096d5f2):
bn_2Dx1D_128x128x64_0..63.png (128 x 128 x 64) and bn_2Dx1D_0..63.png (64 x 64 x 64), 8-bit grey, one z slice a file.
Falcor's readme there: void and cluster, energy only within a slice or along z; each texture fully blue noise, and each
pixel also 1D blue noise over z. build.ps1 converts them at build time into rt_blue_noise.h in the build folder; the helper
uploads them once as one R8G8 128 x 128 x 64 array (R the 128 x 128 x 64 mask, G the 64 x 64 x 64 one tiled 2 x 2;
rt_sun.hlsli sun_blue_noise). They are spatio-temporal blue-noise masks of the kind of Wolfe et al. 2022, "Spatiotemporal
Blue Noise Masks" (the option NVIDIA NRD's README names for SIGMA's samples). NVIDIA NRD-Sample's own form, the ranking
and scrambling tables of Heitz et al. 2019, is not used. Credit: NVIDIA Falcor (the masks). Falcor's licence, as in its
LICENSE.md:

Copyright (c) 2020, NVIDIA CORPORATION. All rights reserved.
Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions
are met:
  * Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
  * Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the distribution.
  * Neither the name of NVIDIA CORPORATION nor the names of its contributors may be used to endorse or promote products derived
    from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
