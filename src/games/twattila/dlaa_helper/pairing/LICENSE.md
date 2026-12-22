Paired-neighbour reuse patterns (unified PT U3 item 4): the eight PNGs in neighborCount5-stdev5.3 and neighborCount3-stdev2.7
are unchanged copies of NVIDIA Falcor's Source/Modules/ReSTIRPathTracing/PairedReusePattern files (github.com/NVIDIAGameWorks/Falcor,
commit 759aad033ff610fb0d82c74f7e0a508d0096d5f2). build.ps1 converts them at build time into rt_pairing_patterns.h in the build
folder (one uint16 a texel: dx = (v & 0xFF) - 128, dy = (v >> 8) - 128, PairedNeighborTransform.slang :97-99; a tile a
neighbour, each tile's rows at its own size's stride, ReSTIRPathTracing.cpp :1248). Credit: NVIDIA Falcor, ReSTIR PT's
paired spatial reuse.

The eight PNGs in neighborCount1-stdev16.0, neighborCount1-stdev10.6, neighborCount3-stdev16.0 and neighborCount3-stdev10.6 are
unchanged copies from the same folder and commit, for the ReSTIR PT module's test arm with neighbours in pairs (R-2560,
rt_pt_pair.hlsli; test\tw_rt_pt_reuse\make_patterns.py writes them as its buffer).

Sun shadow blue noise (R-1819 #5): the 2Dx1D spatio-temporal blue-noise masks in blue_noise\ (bn_2Dx1D_128x128x64_*.png and
bn_2Dx1D_*.png, unchanged copies of Falcor's data/bluenoise/2Dx1D, made with void and cluster as its readme says) are built
into rt_blue_noise.h the same way. They are spatio-temporal blue-noise masks of the kind of Wolfe et al. 2022, "Spatiotemporal
Blue Noise Masks". NVIDIA NRD-Sample's own form, the ranking and scrambling tables of Heitz et al. 2019, is not used. Credit:
NVIDIA Falcor (the masks). All of them are under Falcor's licence, as in its LICENSE.md:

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
